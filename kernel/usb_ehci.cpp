#include "usb_ehci.hpp"
#include "io.hpp"
#include "pci.hpp"

namespace hudson::usb {

namespace {

// EHCI Capability & Operational register offsets
constexpr uint32_t CAP_CAPLENGTH = 0x00;
constexpr uint32_t CAP_HCSPARAMS = 0x04;
constexpr uint32_t CAP_HCCPARAMS = 0x08;

constexpr uint32_t OP_USBCMD        = 0x00;
constexpr uint32_t OP_USBSTS        = 0x04;
constexpr uint32_t OP_CTRLDSSEGMENT = 0x10;
constexpr uint32_t OP_PERIODICLIST  = 0x14;
constexpr uint32_t OP_ASYNCLISTADDR = 0x18;
constexpr uint32_t OP_CONFIGFLAG    = 0x40;
constexpr uint32_t OP_PORTSC        = 0x44;

constexpr uint32_t T_PTR_TERM = 1u;

struct alignas(32) EhciQtd {
    volatile uint32_t next_qtd;
    volatile uint32_t alt_next_qtd;
    volatile uint32_t token;
    volatile uint32_t buffer[5];
};

struct alignas(64) EhciQh {
    volatile uint32_t horiz_link;
    volatile uint32_t ep_char;
    volatile uint32_t ep_caps;
    volatile uint32_t cur_qtd;
    volatile uint32_t next_qtd;
    volatile uint32_t alt_next_qtd;
    volatile uint32_t token;
    volatile uint32_t buffer[5];
    uint32_t          pad[4];
};

struct alignas(8) UsbSetup {
    uint8_t  bmRequestType;
    uint8_t  bRequest;
    uint16_t wValue;
    uint16_t wIndex;
    uint16_t wLength;
};

// DMA structures in identity-mapped low memory (.bss)
alignas(4096) volatile uint32_t g_periodic_list[1024];
EhciQh  g_ctrl_qh;
EhciQh  g_intr_qh;
EhciQtd g_qtd[3];
EhciQtd g_intr_qtd;
UsbSetup g_setup;
alignas(32) uint8_t g_dma_buf[256];
alignas(32) uint8_t g_intr_buf[8];

EhciStatus g_status{};
volatile uint8_t* g_cap = nullptr;
volatile uint8_t* g_op  = nullptr;

uint8_t  g_prev_keys[6]{};
bool     g_caps_lock   = false;
uint8_t  g_intr_toggle = 0;

// Software typematic repeat state (USB HID boot keyboards don't repeat in HW)
uint8_t  g_repeat_usage = 0;
uint8_t  g_repeat_mods  = 0;
uint64_t g_repeat_next  = 0;
bool     g_repeat_fast  = false;

constexpr uint64_t REPEAT_DELAY_CYCLES    = 800000000ULL; // ~400 ms @ 2 GHz
constexpr uint64_t REPEAT_INTERVAL_CYCLES =  70000000ULL; // ~35 ms @ 2 GHz

inline uint64_t read_tsc() {
    uint32_t lo, hi;
    asm volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (static_cast<uint64_t>(hi) << 32) | lo;
}

inline uint32_t mmio_read32(volatile uint8_t* base, uint32_t off) {
    return *reinterpret_cast<volatile uint32_t*>(base + off);
}

inline void mmio_write32(volatile uint8_t* base, uint32_t off, uint32_t val) {
    *reinterpret_cast<volatile uint32_t*>(base + off) = val;
}

inline uint32_t phys32(const volatile void* ptr) {
    return static_cast<uint32_t>(reinterpret_cast<uint64_t>(ptr));
}

void delay_us(uint32_t us) {
    for (uint32_t i = 0; i < us; ++i) {
        (void)io::inb(0x80);
    }
}

void zero_mem(volatile void* p, uint32_t bytes) {
    auto* b = reinterpret_cast<volatile uint8_t*>(p);
    for (uint32_t i = 0; i < bytes; ++i) {
        b[i] = 0;
    }
}

void init_qtd(EhciQtd& q, uint32_t next, uint8_t pid, uint8_t toggle, uint16_t len, const volatile void* buf) {
    zero_mem(&q, sizeof(q));
    q.next_qtd     = next;
    q.alt_next_qtd = T_PTR_TERM;
    q.token        = (static_cast<uint32_t>(toggle) << 31) |
                     (static_cast<uint32_t>(len) << 16) |
                     (3u << 10) | // CERR = 3
                     (static_cast<uint32_t>(pid & 3u) << 8) |
                     0x80u;      // Active
    if (buf != nullptr && len > 0) {
        q.buffer[0] = phys32(buf);
    }
}

bool control_transfer(uint8_t addr, uint8_t max_pkt, const UsbSetup& setup, void* data, bool dir_in) {
    if (!g_status.controller_ready) {
        return false;
    }

    g_setup = setup;
    const uint16_t len = setup.wLength;
    if (len > sizeof(g_dma_buf)) {
        return false;
    }
    if (!dir_in && data != nullptr && len > 0) {
        auto* src = reinterpret_cast<const uint8_t*>(data);
        for (uint16_t i = 0; i < len; ++i) g_dma_buf[i] = src[i];
    }

    // Build qTD chain: SETUP -> [DATA] -> STATUS
    const uint32_t status_ptr = phys32(&g_qtd[2]);
    const uint32_t data_ptr   = (len > 0) ? phys32(&g_qtd[1]) : status_ptr;

    init_qtd(g_qtd[0], data_ptr, 2 /* SETUP */, 0, 8, &g_setup);
    if (len > 0) {
        init_qtd(g_qtd[1], status_ptr, dir_in ? 1 /* IN */ : 0 /* OUT */, 1, len, g_dma_buf);
    }
    init_qtd(g_qtd[2], T_PTR_TERM, (len > 0 && dir_in) ? 0 /* OUT */ : 1 /* IN */, 1, 0, nullptr);

    // Configure control QH (H=1 self-looping async list)
    zero_mem(&g_ctrl_qh, sizeof(g_ctrl_qh));
    g_ctrl_qh.horiz_link = phys32(&g_ctrl_qh) | 0x02u; // QH type
    g_ctrl_qh.ep_char    = (static_cast<uint32_t>(max_pkt) << 16) |
                           (1u << 15) | // H = Head of Reclamation List
                           (1u << 14) | // DTC = Data Toggle Control from qTD
                           (2u << 12) | // EPS = High-Speed
                           static_cast<uint32_t>(addr & 0x7Fu);
    g_ctrl_qh.ep_caps    = (1u << 30); // Mult = 1
    g_ctrl_qh.next_qtd   = phys32(&g_qtd[0]);
    g_ctrl_qh.alt_next_qtd = T_PTR_TERM;

    mmio_write32(g_op, OP_ASYNCLISTADDR, phys32(&g_ctrl_qh));
    uint32_t cmd = mmio_read32(g_op, OP_USBCMD);
    mmio_write32(g_op, OP_USBCMD, cmd | (1u << 5)); // Enable Async Schedule

    // Wait for status qTD to complete (Active bit 7 cleared)
    bool ok = false;
    for (uint32_t i = 0; i < 100000; ++i) {
        const uint32_t tok = g_qtd[2].token;
        if ((tok & 0x80u) == 0) {
            ok = (tok & 0x40u) == 0; // Not Halted
            break;
        }
        delay_us(10);
    }

    cmd = mmio_read32(g_op, OP_USBCMD);
    mmio_write32(g_op, OP_USBCMD, cmd & ~(1u << 5));

    if (ok && dir_in && data != nullptr && len > 0) {
        auto* dst = reinterpret_cast<uint8_t*>(data);
        for (uint16_t i = 0; i < len; ++i) dst[i] = g_dma_buf[i];
    }
    return ok;
}

void arm_interrupt_in() {
    init_qtd(g_intr_qtd, T_PTR_TERM, 1 /* IN */, g_intr_toggle, 8, g_intr_buf);
    g_intr_toggle ^= 1u;

    zero_mem(&g_intr_qh, sizeof(g_intr_qh));
    g_intr_qh.horiz_link   = T_PTR_TERM;
    g_intr_qh.ep_char      = (8u << 16) | // MaxPacket = 8
                             (1u << 14) | // DTC
                             (2u << 12) | // High-Speed
                             (static_cast<uint32_t>(g_status.kbd_ep & 0x0Fu) << 8) |
                             static_cast<uint32_t>(g_status.kbd_addr & 0x7Fu);
    g_intr_qh.ep_caps      = (1u << 30) | 0x01u; // Mult=1, S-Mask=1 (uframe 0)
    g_intr_qh.next_qtd     = phys32(&g_intr_qtd);
    g_intr_qh.alt_next_qtd = T_PTR_TERM;

    const uint32_t qh_ptr = phys32(&g_intr_qh) | 0x02u;
    for (uint32_t i = 0; i < 1024; i += 8) {
        g_periodic_list[i] = qh_ptr;
    }

    uint32_t cmd = mmio_read32(g_op, OP_USBCMD);
    mmio_write32(g_op, OP_USBCMD, cmd | (1u << 4)); // Enable Periodic Schedule
}

bool try_enumerate_device(uint8_t new_addr) {
    uint8_t dev_desc[18]{};
    if (!control_transfer(0, 64, UsbSetup{0x80, 6, 0x0100, 0, 8}, dev_desc, true)) {
        return false;
    }
    uint8_t max_pkt = dev_desc[7];
    if (max_pkt == 0) max_pkt = 8;

    // SET_ADDRESS
    if (!control_transfer(0, max_pkt, UsbSetup{0x00, 5, new_addr, 0, 0}, nullptr, false)) {
        return false;
    }
    delay_us(2000);

    // GET_DESCRIPTOR(DEVICE, 18)
    if (!control_transfer(new_addr, max_pkt, UsbSetup{0x80, 6, 0x0100, 0, 18}, dev_desc, true)) {
        return false;
    }

    // GET_DESCRIPTOR(CONFIG, 9) then full config
    uint8_t cfg[128]{};
    if (!control_transfer(new_addr, max_pkt, UsbSetup{0x80, 6, 0x0200, 0, 9}, cfg, true)) {
        return false;
    }
    uint16_t total_len = static_cast<uint16_t>(cfg[2]) | (static_cast<uint16_t>(cfg[3]) << 8);
    if (total_len > sizeof(cfg)) total_len = sizeof(cfg);
    if (!control_transfer(new_addr, max_pkt, UsbSetup{0x80, 6, 0x0200, 0, total_len}, cfg, true)) {
        return false;
    }

    const uint8_t cfg_val = cfg[5];

    // If it's a USB Hub (bDeviceClass == 9), power & reset its downstream ports
    if (dev_desc[4] == 0x09u) {
        if (!control_transfer(new_addr, max_pkt, UsbSetup{0x00, 9, cfg_val, 0, 0}, nullptr, false)) {
            return false;
        }
        uint8_t hub_desc[16]{};
        if (control_transfer(new_addr, max_pkt, UsbSetup{0xA0, 6, 0x2900, 0, 9}, hub_desc, true)) {
            const uint8_t nports = hub_desc[2];
            for (uint8_t p = 1; p <= nports && p <= 8; ++p) {
                (void)control_transfer(new_addr, max_pkt, UsbSetup{0x23, 3, 8 /* PORT_POWER */, p, 0}, nullptr, false);
            }
            delay_us(20000);
            for (uint8_t p = 1; p <= nports && p <= 8 && !g_status.keyboard_connected; ++p) {
                uint32_t port_st = 0;
                if (control_transfer(new_addr, max_pkt, UsbSetup{0xA3, 0, 0, p, 4}, &port_st, true)) {
                    if ((port_st & 0x01u) != 0) {
                        (void)control_transfer(new_addr, max_pkt, UsbSetup{0x23, 3, 4 /* PORT_RESET */, p, 0}, nullptr, false);
                        delay_us(50000);
                        (void)control_transfer(new_addr, max_pkt, UsbSetup{0x23, 1, 20 /* C_PORT_RESET */, p, 0}, nullptr, false);
                        (void)try_enumerate_device(static_cast<uint8_t>(new_addr + p));
                    }
                }
            }
        }
        return g_status.keyboard_connected;
    }

    // Parse interfaces for HID Boot Keyboard (Class=3, Sub=1, Proto=1)
    uint8_t kbd_iface = 0;
    uint8_t kbd_ep    = 0;
    bool    found_kbd = false;
    bool    in_kbd_if = false;

    uint16_t idx = 0;
    while (idx + 2 <= total_len) {
        const uint8_t dlen  = cfg[idx];
        const uint8_t dtype = cfg[idx + 1];
        if (dlen < 2 || idx + dlen > total_len) break;

        if (dtype == 4 && dlen >= 9) {
            in_kbd_if = (cfg[idx + 5] == 0x03u && cfg[idx + 6] == 0x01u && cfg[idx + 7] == 0x01u);
            if (in_kbd_if) {
                kbd_iface = cfg[idx + 2];
            }
        } else if (dtype == 5 && dlen >= 7 && in_kbd_if) {
            const uint8_t ep_addr = cfg[idx + 2];
            const uint8_t ep_attr = cfg[idx + 3];
            if ((ep_addr & 0x80u) != 0 && (ep_attr & 0x03u) == 3u) {
                kbd_ep    = ep_addr & 0x0Fu;
                found_kbd = true;
                break;
            }
        }
        idx = static_cast<uint16_t>(idx + dlen);
    }

    if (!found_kbd) {
        return false;
    }

    // SET_CONFIGURATION & SET_PROTOCOL(0 = Boot Protocol)
    (void)control_transfer(new_addr, max_pkt, UsbSetup{0x00, 9, cfg_val, 0, 0}, nullptr, false);
    (void)control_transfer(new_addr, max_pkt, UsbSetup{0x21, 0x0B, 0, kbd_iface, 0}, nullptr, false);

    g_status.keyboard_connected = true;
    g_status.kbd_addr           = new_addr;
    g_status.kbd_ep             = kbd_ep;
    g_intr_toggle               = 0;
    arm_interrupt_in();
    return true;
}

int translate_hid_usage(uint8_t usage, uint8_t mods) {
    const bool shift = (mods & 0x22u) != 0; // Left or Right Shift
    const bool ctrl  = (mods & 0x11u) != 0; // Left or Right Ctrl

    if (usage >= 0x04u && usage <= 0x1Du) {
        const char base = static_cast<char>('a' + (usage - 0x04u));
        if (ctrl) {
            return (base - 'a') + 1; // Ctrl+A=1 ... Ctrl+S=0x13, Ctrl+X=0x18
        }
        return (shift ^ g_caps_lock) ? static_cast<char>(base - 'a' + 'A') : base;
    }

    if (usage >= 0x1Eu && usage <= 0x27u) {
        static constexpr char kDigits[]    = "1234567890";
        static constexpr char kShifted[]   = "!@#$%^&*()";
        const uint8_t idx = usage - 0x1Eu;
        return shift ? kShifted[idx] : kDigits[idx];
    }

    switch (usage) {
        case 0x28: return '\n'; // Enter
        case 0x2A: return '\b'; // Backspace
        case 0x2B: return '\t'; // Tab
        case 0x2C: return ' ';  // Space
        case 0x2D: return shift ? '_' : '-';
        case 0x2E: return shift ? '+' : '=';
        case 0x2F: return shift ? '{' : '[';
        case 0x30: return shift ? '}' : ']';
        case 0x31: return shift ? '|' : '\\';
        case 0x33: return shift ? ':' : ';';
        case 0x34: return shift ? '"' : '\'';
        case 0x35: return shift ? '~' : '`';
        case 0x36: return shift ? '<' : ',';
        case 0x37: return shift ? '>' : '.';
        case 0x38: return shift ? '?' : '/';
        case 0x39: g_caps_lock = !g_caps_lock; return 0;
        case 0x4F: return 0x103; // Right Arrow
        case 0x50: return 0x102; // Left Arrow
        case 0x51: return 0x101; // Down Arrow
        case 0x52: return 0x100; // Up Arrow
        default:   return 0;
    }
}

} // namespace

void init() {
    g_status = EhciStatus{};
    for (uint32_t i = 0; i < 1024; ++i) g_periodic_list[i] = T_PTR_TERM;

    pci::DeviceLocation loc{};
    uint64_t bar0 = 0;
    if (!pci::find_ehci(loc, bar0)) {
        return;
    }

    g_status.controller_found = true;
    g_status.mmio_base        = bar0;
    pci::enable_bus_master(loc.bus, loc.dev, loc.func);

    g_cap = reinterpret_cast<volatile uint8_t*>(bar0);
    const uint8_t caplen = *g_cap;
    g_op = g_cap + caplen;

    const uint32_t hcsparams = mmio_read32(g_cap, CAP_HCSPARAMS);
    const uint32_t hccparams = mmio_read32(g_cap, CAP_HCCPARAMS);
    g_status.num_ports       = static_cast<uint8_t>(hcsparams & 0x0Fu);

    // BIOS -> OS Legacy Support handoff if EECP is present
    uint8_t eecp = static_cast<uint8_t>((hccparams >> 8) & 0xFFu);
    if (eecp >= 0x40u) {
        uint32_t leg = pci::read32(loc.bus, loc.dev, loc.func, eecp);
        if ((leg & 0xFFu) == 0x01u) {
            pci::write32(loc.bus, loc.dev, loc.func, eecp, leg | (1u << 24));
            for (uint32_t i = 0; i < 10000; ++i) {
                if ((pci::read32(loc.bus, loc.dev, loc.func, eecp) & (1u << 16)) == 0) break;
                delay_us(10);
            }
        }
    }

    // Halt and reset EHCI controller
    uint32_t cmd = mmio_read32(g_op, OP_USBCMD);
    mmio_write32(g_op, OP_USBCMD, cmd & ~1u);
    for (uint32_t i = 0; i < 5000; ++i) {
        if ((mmio_read32(g_op, OP_USBSTS) & (1u << 12)) != 0) break;
        delay_us(10);
    }

    mmio_write32(g_op, OP_USBCMD, 2u); // HCRESET
    for (uint32_t i = 0; i < 10000; ++i) {
        if ((mmio_read32(g_op, OP_USBCMD) & 2u) == 0) break;
        delay_us(10);
    }

    mmio_write32(g_op, OP_CTRLDSSEGMENT, 0);
    mmio_write32(g_op, OP_PERIODICLIST, phys32(g_periodic_list));
    mmio_write32(g_op, OP_CONFIGFLAG, 1u);
    mmio_write32(g_op, OP_USBCMD, 1u); // Run
    for (uint32_t i = 0; i < 5000; ++i) {
        if ((mmio_read32(g_op, OP_USBSTS) & (1u << 12)) == 0) {
            g_status.controller_ready = true;
            break;
        }
        delay_us(10);
    }
    if (!g_status.controller_ready) return;

    // Scan root hub ports
    for (uint8_t p = 0; p < g_status.num_ports && !g_status.keyboard_connected; ++p) {
        const uint32_t reg = OP_PORTSC + p * 4u;
        uint32_t sc = mmio_read32(g_op, reg);
        if ((sc & (1u << 12)) == 0) {
            mmio_write32(g_op, reg, sc | (1u << 12)); // Port Power
            delay_us(20000);
            sc = mmio_read32(g_op, reg);
        }
        if ((sc & 0x01u) == 0) continue; // Not connected

        // Low-speed device (LineStatus == 0x1) belongs to companion controller
        if (((sc >> 10) & 0x03u) == 0x01u) continue;

        // Reset port
        mmio_write32(g_op, reg, (sc & ~0x04u) | (1u << 8));
        delay_us(50000);
        sc = mmio_read32(g_op, reg);
        mmio_write32(g_op, reg, sc & ~(1u << 8));
        delay_us(10000);

        sc = mmio_read32(g_op, reg);
        if ((sc & 0x04u) != 0) { // Port Enabled
            (void)try_enumerate_device(1);
        }
    }
}

bool poll_key(int& out_key) {
    if (!g_status.keyboard_connected) {
        return false;
    }

    const uint32_t tok = g_intr_qtd.token;
    if ((tok & 0x80u) != 0) {
        // No new USB report yet — emit software typematic repeat if a key is held
        if (g_repeat_usage != 0 && read_tsc() >= g_repeat_next) {
            const int rep_key = translate_hid_usage(g_repeat_usage, g_repeat_mods);
            g_repeat_next = read_tsc() + REPEAT_INTERVAL_CYCLES;
            g_repeat_fast = true;
            if (rep_key != 0) {
                out_key = rep_key;
                return true;
            }
        }
        return false;
    }

    int result = 0;
    if ((tok & 0x40u) == 0) { // No error/halt
        const uint8_t mods = g_intr_buf[0];
        bool repeat_still_down = false;
        uint8_t new_usage = 0;

        for (int i = 2; i < 8; ++i) {
            const uint8_t usage = g_intr_buf[i];
            if (usage == 0) continue;
            if (usage == g_repeat_usage) repeat_still_down = true;

            bool already_down = false;
            for (int j = 0; j < 6; ++j) {
                if (g_prev_keys[j] == usage) {
                    already_down = true;
                    break;
                }
            }
            if (!already_down && result == 0) {
                new_usage = usage;
                result    = translate_hid_usage(usage, mods);
            }
        }

        if (new_usage != 0) {
            g_repeat_usage = new_usage;
            g_repeat_mods  = mods;
            g_repeat_next  = read_tsc() + REPEAT_DELAY_CYCLES;
            g_repeat_fast  = false;
        } else if (!repeat_still_down) {
            g_repeat_usage = 0;
            g_repeat_fast  = false;
        } else {
            g_repeat_mods = mods;
        }

        for (int j = 0; j < 6; ++j) {
            g_prev_keys[j] = g_intr_buf[2 + j];
        }
    }

    // Re-arm next Interrupt IN transfer
    arm_interrupt_in();

    if (result != 0) {
        out_key = result;
        return true;
    }

    if (g_repeat_usage != 0 && read_tsc() >= g_repeat_next) {
        const int rep_key = translate_hid_usage(g_repeat_usage, g_repeat_mods);
        g_repeat_next = read_tsc() + REPEAT_INTERVAL_CYCLES;
        g_repeat_fast = true;
        if (rep_key != 0) {
            out_key = rep_key;
            return true;
        }
    }
    return false;
}

EhciStatus get_status() {
    return g_status;
}

} // namespace hudson::usb
