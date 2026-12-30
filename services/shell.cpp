#include "shell.hpp"
#include "../kernel/core/types.hpp"
#include "../kernel/io.hpp"
#include "../kernel/keyboard.hpp"
#include "../kernel/usb_ehci.hpp"
#include "../kernel/vfs.hpp"
#include "../kernel/vga.hpp"
#include "editor.hpp"
#include "hrc.hpp"
#include "micropython.hpp"
#include "vga_server.hpp"

namespace hudson::services::shell {

namespace {

void out_str(const char* s, uint64_t color_hint = 0) {
    (void)ipc::call_write_str(EP_SERIAL, TASK_INIT, s);

    Message req{};
    Message rep{};
    req.tag     = OP_WRITE_PTR;
    req.flags   = 0xFFFFFFFFu;
    req.length  = str_len(s);
    req.args[0] = reinterpret_cast<uint64_t>(s);
    req.args[1] = req.length;
    req.args[2] = color_hint;
    (void)ipc::call(EP_DISPLAY, TASK_INIT, req, rep);
}

void out_char(char ch) {
    Message req{};
    Message rep{};
    req.tag     = OP_PUT_CHAR;
    req.args[0] = static_cast<uint64_t>(static_cast<uint8_t>(ch));
    (void)ipc::call(EP_DISPLAY, TASK_INIT, req, rep);
    (void)ipc::call(EP_SERIAL, TASK_INIT, req, rep);
}

void out_u64(uint64_t val) {
    char buf[24];
    char tmp[24];
    uint32_t n = 0;
    if (val == 0) {
        tmp[n++] = '0';
    } else {
        while (val > 0 && n < sizeof(tmp)) {
            tmp[n++] = static_cast<char>('0' + (val % 10));
            val /= 10;
        }
    }
    uint32_t i = 0;
    while (n > 0) buf[i++] = tmp[--n];
    buf[i] = '\0';
    out_str(buf);
}

void clear_screen(const boot::DetectedFirmware& fw) {
    Message req{};
    Message rep{};
    req.tag = OP_CLEAR;
    if (fw.is_uefi && fw.has_gop) {
        req.args[0] = (0x10u << 16) | (0x18u << 8) | 0x28u;
    } else {
        req.args[0] = vga_srv::pack_vga_colors(
            static_cast<uint8_t>(vga::Color::LightGray),
            static_cast<uint8_t>(vga::Color::Blue)
        );
    }
    (void)ipc::call(EP_DISPLAY, TASK_INIT, req, rep);
}

bool eq_str(const char* a, const char* b) {
    uint32_t i = 0;
    while (a[i] != '\0' && b[i] != '\0') {
        if (a[i] != b[i]) return false;
        ++i;
    }
    return a[i] == b[i];
}

void print_prompt() {
    char path[128];
    vfs::get_abs_path(vfs::get_cwd(), path, sizeof(path));
    out_str(path, 3);
    out_str(" > ", 3);
}

void cmd_help() {
    out_str("HudsonOS Commands:\n", 3);
    out_str("  help        - show this help\n");
    out_str("  clear       - clear screen\n");
    out_str("  ls [path]   - list directory contents\n");
    out_str("  cd <dir>    - change directory\n");
    out_str("  pwd         - print working directory\n");
    out_str("  mkdir <dir> - create directory\n");
    out_str("  touch <f>   - create empty file\n");
    out_str("  rm <name>   - remove file or empty directory\n");
    out_str("  cat <file>  - print file contents\n");
    out_str("  nano <file> - text editor (^S save, ^X exit)\n");
    out_str("  python run <f> - run Python script (MicroPython)\n");
    out_str("  ps          - list hrc services & PIDs\n");
    out_str("  hrc         - re-verify /core/hrc.conf\n");
    out_str("  fwinfo      - firmware info (BIOS vs UEFI)\n");
    out_str("  kbinfo      - keyboard & USB 2.0 EHCI info\n");
    out_str("  ipcinfo     - microkernel fast-IPC benchmark & stats\n");
    out_str("  uname       - OS version\n");
    out_str("  reboot/halt - reboot or halt system\n");
}

void cmd_fwi(const boot::DetectedFirmware& fw) {
    out_str("Firmware : ", 3); out_str(fw.name); out_str("\n");
    out_str("Detected : ", 3); out_str(fw.reason); out_str("\n");
    out_str("Display  : ", 3); out_str(fw.display); out_str("\n");
}

void cmd_kbi() {
    const usb::EhciStatus usb_st = usb::get_status();
    out_str("Active input  : ", 3);
    out_str(keyboard::source_name(keyboard::last_source()));
    out_str("\n");

    out_str("USB 2.0 EHCI  : ", 3);
    if (!usb_st.controller_found) {
        out_str("No EHCI controller on PCI\n");
    } else if (!usb_st.controller_ready) {
        out_str("EHCI found, init failed\n");
    } else if (usb_st.keyboard_connected) {
        out_str("Ready - USB HID Keyboard connected (addr=");
        out_u64(usb_st.kbd_addr);
        out_str(", ep=");
        out_u64(usb_st.kbd_ep);
        out_str(")\n");
    } else {
        out_str("Ready (no USB HID keyboard attached)\n");
    }

    out_str("PS/2 (i8042)  : ", 3); out_str("Enabled (ports 0x60/0x64)\n");
    out_str("Serial (COM1) : ", 3); out_str("Enabled (port 0x3F8)\n");
}

void cmd_ipc(const ipc::BenchmarkResult& bench) {
    out_str("Fast IPC latency : ", 3);
    out_u64(bench.cycles_per_call);
    out_str(" cycles/call (64B cache-line msg)\n");

    for (EndpointId ep = 1; ep <= EP_KEYBOARD; ++ep) {
        const ipc::EndpointStats st = ipc::get_stats(ep);
        out_str("  ");
        out_str(ipc::get_endpoint_name(ep));
        out_str(": fast=");
        out_u64(st.fast_calls);
        out_str(" async_tx=");
        out_u64(st.async_sent);
        out_str("\n");
    }
}

void cmd_lsc(const char* arg) {
    const uint32_t target = (arg[0] != '\0')
                                ? vfs::resolve(arg, vfs::get_cwd())
                                : vfs::get_cwd();
    const vfs::Node* dir = vfs::get_node(target);
    if (dir == nullptr || dir->type != vfs::NodeType::Dir) {
        out_str("ls: directory not found\n", 2);
        return;
    }

    uint32_t idx = 0;
    uint32_t count = 0;
    while (true) {
        const uint32_t cid = vfs::next_child(target, idx);
        if (cid == vfs::INVALID_NODE) break;
        const vfs::Node* child = vfs::get_node(cid);
        if (child != nullptr) {
            if (child->type == vfs::NodeType::Dir) {
                out_str("  [DIR]  ", 3);
                out_str(child->name);
                out_str("/\n");
            } else {
                out_str("  [FILE] ");
                out_str(child->name);
                out_str(" (");
                out_u64(child->size);
                out_str("B)\n");
            }
            ++count;
        }
        idx = cid + 1;
    }
    if (count == 0) {
        out_str("  (empty)\n");
    }
}

void cmd_psv() {
    const uint32_t n = hrc::service_count();
    for (uint32_t i = 0; i < n; ++i) {
        const hrc::ServiceEntry* e = hrc::get_service(i);
        if (e == nullptr) continue;
        out_str("(pid ");
        out_u64(e->pid);
        out_str(") ");
        out_str(e->name);
        out_str(e->ok ? " [OK]\n" : " [FAIL]\n", e->ok ? 1 : 2);
    }
}

void execute_line(char* line, const boot::DetectedFirmware& fw, const ipc::BenchmarkResult& bench) {
    // Trim leading spaces
    char* p = line;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p == '\0') return;

    // Split command & first argument
    char* cmd = p;
    while (*p != '\0' && *p != ' ' && *p != '\t') ++p;
    if (*p != '\0') {
        *p++ = '\0';
        while (*p == ' ' || *p == '\t') ++p;
    }
    char* arg = p;
    // Trim trailing spaces on arg
    uint32_t alen = str_len(arg);
    while (alen > 0 && (arg[alen - 1] == ' ' || arg[alen - 1] == '\t')) {
        arg[--alen] = '\0';
    }

    if (eq_str(cmd, "help")) {
        cmd_help();
    } else if (eq_str(cmd, "clear")) {
        clear_screen(fw);
    } else if (eq_str(cmd, "fwinfo")) {
        cmd_fwi(fw);
    } else if (eq_str(cmd, "kbinfo")) {
        cmd_kbi();
    } else if (eq_str(cmd, "ipcinfo")) {
        cmd_ipc(bench);
    } else if (eq_str(cmd, "ls")) {
        cmd_lsc(arg);
    } else if (eq_str(cmd, "cd")) {
        if (!vfs::set_cwd(arg)) {
            out_str("cd: directory not found\n", 2);
        }
    } else if (eq_str(cmd, "pwd")) {
        char path[128];
        vfs::get_abs_path(vfs::get_cwd(), path, sizeof(path));
        out_str(path);
        out_str("\n");
    } else if (eq_str(cmd, "mkdir")) {
        if (arg[0] == '\0' || vfs::create_dir(arg, vfs::get_cwd()) == vfs::INVALID_NODE) {
            out_str("mkdir: failed\n", 2);
        }
    } else if (eq_str(cmd, "touch")) {
        if (arg[0] == '\0' || vfs::create_file(arg, vfs::get_cwd()) == vfs::INVALID_NODE) {
            out_str("touch: failed\n", 2);
        }
    } else if (eq_str(cmd, "rm")) {
        if (arg[0] == '\0' || !vfs::remove_node(arg, vfs::get_cwd())) {
            out_str("rm: failed (not found or non-empty dir)\n", 2);
        }
    } else if (eq_str(cmd, "cat")) {
        const uint32_t id = vfs::resolve(arg, vfs::get_cwd());
        const vfs::Node* n = vfs::get_node(id);
        if (n == nullptr || n->type != vfs::NodeType::File) {
            out_str("cat: file not found\n", 2);
        } else {
            out_str(n->data);
            if (n->size == 0 || n->data[n->size - 1] != '\n') out_str("\n");
        }
    } else if (eq_str(cmd, "nano")) {
        if (arg[0] == '\0') {
            out_str("nano: usage: nano <file>\n", 2);
        } else {
            uint32_t id = vfs::resolve(arg, vfs::get_cwd());
            if (id == vfs::INVALID_NODE) {
                id = vfs::create_file(arg, vfs::get_cwd());
            }
            const vfs::Node* n = vfs::get_node(id);
            if (n == nullptr || n->type != vfs::NodeType::File) {
                out_str("nano: cannot open target\n", 2);
            } else {
                editor::open(id, fw);
                clear_screen(fw);
            }
        }
    } else if (eq_str(cmd, "python")) {
        // Supports: "python run <file>" or "python <file>" or "python --version"
        char* sub = arg;
        char* target = sub;
        char* sp = sub;
        while (*sp != '\0' && *sp != ' ' && *sp != '\t') ++sp;
        if (*sp != '\0') {
            *sp++ = '\0';
            while (*sp == ' ' || *sp == '\t') ++sp;
            target = sp;
        }
        if (eq_str(sub, "--version") || eq_str(sub, "-V")) {
            out_str("MicroPython (official core) on HudsonOS alpha 0.2.0.1 x86_64\n", 3);
        } else if (eq_str(sub, "run")) {
            if (target[0] == '\0') {
                out_str("python: usage: python run <file.py>\n", 2);
            } else {
                const uint32_t id = vfs::resolve(target, vfs::get_cwd());
                const vfs::Node* n = vfs::get_node(id);
                if (n == nullptr || n->type != vfs::NodeType::File) {
                    out_str("python: file not found\n", 2);
                } else {
                    (void)micropython::run_source(n->data, n->size);
                }
            }
        } else if (sub[0] != '\0' && target == sub) {
            const uint32_t id = vfs::resolve(sub, vfs::get_cwd());
            const vfs::Node* n = vfs::get_node(id);
            if (n == nullptr || n->type != vfs::NodeType::File) {
                out_str("python: file not found\n", 2);
            } else {
                (void)micropython::run_source(n->data, n->size);
            }
        } else {
            out_str("python: usage: python run <file.py>\n", 2);
        }
    } else if (eq_str(cmd, "ps")) {
        cmd_psv();
    } else if (eq_str(cmd, "hrc")) {
        if (!hrc::boot_and_verify()) {
            for (;;) asm volatile("cli; hlt");
        }
    } else if (eq_str(cmd, "uname")) {
        out_str("HudsonOS alpha 0.2.0.1 x86_64 Microkernel (BIOS/UEFI + USB 2.0 EHCI + hrc)\n", 3);
    } else if (eq_str(cmd, "reboot")) {
        out_str("Rebooting...\n");
        io::outb(0x64, 0xFE);
        for (;;) asm volatile("cli; hlt");
    } else if (eq_str(cmd, "halt")) {
        out_str("System halted.\n");
        for (;;) asm volatile("cli; hlt");
    } else {
        out_str("Unknown command: ");
        out_str(cmd);
        out_str(" (type 'help')\n");
    }
}

} // namespace

[[noreturn]] void run(const boot::DetectedFirmware& fw, const ipc::BenchmarkResult& bench) {
    micropython::set_context(fw, bench);
    out_str("\nType 'help' for commands.\n", 4);
    print_prompt();

    char     line[128];
    uint32_t len = 0;

    Message poll_req{};
    Message poll_rep{};
    poll_req.tag = OP_POLL_CHAR;

    for (;;) {
        if (ipc::call(EP_KEYBOARD, TASK_INIT, poll_req, poll_rep) == ipc::Status::Ok &&
            poll_rep.tag == OP_CHAR) {
            const int key = static_cast<int>(poll_rep.args[0]);

            if (key == '\n') {
                out_char('\n');
                line[len] = '\0';
                execute_line(line, fw, bench);
                len = 0;
                print_prompt();
            } else if (key == '\b') {
                if (len > 0) {
                    --len;
                    out_char('\b');
                }
            } else if (key >= ' ' && key <= '~') {
                if (len + 1 < sizeof(line)) {
                    line[len++] = static_cast<char>(key);
                    out_char(static_cast<char>(key));
                }
            }
        } else {
            asm volatile("pause");
        }
    }
}

} // namespace hudson::services::shell
