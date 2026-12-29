#include "keyboard.hpp"
#include "io.hpp"
#include "usb_ehci.hpp"

namespace hudson::keyboard {

namespace {

constexpr uint16_t PS2_DATA   = 0x60;
constexpr uint16_t PS2_STATUS = 0x64;
constexpr uint16_t COM1       = 0x3F8;

bool        g_left_shift  = false;
bool        g_right_shift = false;
bool        g_ctrl        = false;
bool        g_caps_lock   = false;
bool        g_extended    = false;
uint8_t     g_serial_esc  = 0;
InputSource g_last_src    = InputSource::None;

constexpr char kMapNormal[128] = {
    0,   27,  '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b', '\t',
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n', 0,  'a', 's',
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0,  '\\','z', 'x', 'c', 'v',
    'b', 'n', 'm', ',', '.', '/', 0,   '*', 0,   ' ', 0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   '7', '8', '9', '-', '4', '5', '6', '+', '1',
    '2', '3', '0', '.', 0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
};

constexpr char kMapShift[128] = {
    0,   27,  '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b', '\t',
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n', 0,  'A', 'S',
    'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0,   '|', 'Z', 'X', 'C', 'V',
    'B', 'N', 'M', '<', '>', '?', 0,   '*', 0,   ' ', 0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   '7', '8', '9', '-', '4', '5', '6', '+', '1',
    '2', '3', '0', '.', 0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
};

inline bool is_alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool handle_scancode(uint8_t sc, int& out_key) {
    if (sc == 0xE0) {
        g_extended = true;
        return false;
    }

    const bool released = (sc & 0x80u) != 0;
    const uint8_t code  = sc & 0x7Fu;

    if (g_extended) {
        g_extended = false;
        if (code == 0x1D) {
            g_ctrl = !released;
            return false;
        }
        if (released) return false;
        switch (code) {
            case 0x48: out_key = KEY_UP;    return true;
            case 0x50: out_key = KEY_DOWN;  return true;
            case 0x4B: out_key = KEY_LEFT;  return true;
            case 0x4D: out_key = KEY_RIGHT; return true;
            default:   return false;
        }
    }

    if (code == 0x2A) { g_left_shift  = !released; return false; }
    if (code == 0x36) { g_right_shift = !released; return false; }
    if (code == 0x1D) { g_ctrl        = !released; return false; }
    if (code == 0x3A && !released) { g_caps_lock = !g_caps_lock; return false; }

    if (released) return false;

    const char base = kMapNormal[code];
    if (base == 0) return false;

    if (g_ctrl && base >= 'a' && base <= 'z') {
        out_key = (base - 'a') + 1;
        return true;
    }

    const bool shift = g_left_shift || g_right_shift;
    if (is_alpha(base)) {
        out_key = (shift ^ g_caps_lock) ? kMapShift[code] : base;
    } else {
        out_key = shift ? kMapShift[code] : base;
    }
    return true;
}

} // namespace

void init() {
    g_left_shift  = false;
    g_right_shift = false;
    g_ctrl        = false;
    g_caps_lock   = false;
    g_extended    = false;
    g_serial_esc  = 0;
    g_last_src    = InputSource::None;

    for (int i = 0; i < 32; ++i) {
        if ((io::inb(PS2_STATUS) & 0x01u) == 0) break;
        (void)io::inb(PS2_DATA);
    }

    usb::init();
}

bool poll_key(int& out_key) {
    // 1. Check USB 2.0 EHCI HID Keyboard
    if (usb::poll_key(out_key)) {
        g_last_src = InputSource::USB;
        return true;
    }

    // 2. Check PS/2 i8042 Keyboard
    const uint8_t status = io::inb(PS2_STATUS);
    if ((status & 0x01u) != 0) {
        const uint8_t data = io::inb(PS2_DATA);
        if ((status & 0x20u) == 0) {
            if (handle_scancode(data, out_key)) {
                g_last_src = InputSource::PS2;
                return true;
            }
        }
    }

    // 3. Check COM1 Serial input (including ANSI arrow sequences ESC [ A/B/C/D)
    if ((io::inb(COM1 + 5) & 0x01u) != 0) {
        const uint8_t c = io::inb(COM1);
        if (g_serial_esc == 1) {
            g_serial_esc = (c == '[') ? 2 : 0;
            return false;
        }
        if (g_serial_esc == 2) {
            g_serial_esc = 0;
            g_last_src = InputSource::Serial;
            switch (c) {
                case 'A': out_key = KEY_UP;    return true;
                case 'B': out_key = KEY_DOWN;  return true;
                case 'C': out_key = KEY_RIGHT; return true;
                case 'D': out_key = KEY_LEFT;  return true;
                default:  return false;
            }
        }
        if (c == 0x1B) {
            g_serial_esc = 1;
            return false;
        }
        g_last_src = InputSource::Serial;
        if (c == '\r') {
            out_key = '\n';
        } else if (c == 0x7F) {
            out_key = '\b';
        } else {
            out_key = static_cast<int>(c);
        }
        return true;
    }

    return false;
}

InputSource last_source() {
    return g_last_src;
}

const char* source_name(InputSource src) {
    switch (src) {
        case InputSource::PS2:    return "PS/2 (i8042)";
        case InputSource::USB:    return "USB 2.0 (EHCI HID)";
        case InputSource::Serial: return "Serial (COM1)";
        default:                  return "None yet";
    }
}

} // namespace hudson::keyboard
