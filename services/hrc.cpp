#include "hrc.hpp"
#include "../kernel/core/ipc.hpp"
#include "../kernel/core/types.hpp"
#include "../kernel/vfs.hpp"

namespace hudson::services::hrc {

namespace {

ServiceEntry g_services[MAX_HRC_SERVICES];
uint32_t     g_count = 0;

bool eq_str(const char* a, const char* b) {
    uint32_t i = 0;
    while (a[i] != '\0' && b[i] != '\0') {
        if (a[i] != b[i]) return false;
        ++i;
    }
    return a[i] == b[i];
}

bool is_known_service(const char* name) {
    return eq_str(name, "serial_srv") ||
           eq_str(name, "display_srv") ||
           eq_str(name, "keyboard_srv") ||
           eq_str(name, "usb_srv") ||
           eq_str(name, "vfs_srv") ||
           eq_str(name, "shell_srv");
}

void u32_to_dec(uint32_t v, char* buf, uint32_t sz) {
    char tmp[16];
    uint32_t n = 0;
    if (v == 0) {
        tmp[n++] = '0';
    } else {
        while (v > 0 && n < sizeof(tmp)) {
            tmp[n++] = static_cast<char>('0' + (v % 10));
            v /= 10;
        }
    }
    uint32_t out = 0;
    while (n > 0 && out + 1 < sz) buf[out++] = tmp[--n];
    buf[out] = '\0';
}

void out_both(const char* s, uint8_t color_hint = 0) {
    (void)ipc::call_write_str(EP_SERIAL, TASK_INIT, s);

    Message req{};
    Message rep{};
    req.tag     = OP_WRITE_PTR;
    req.flags   = 0xFFFFFFFFu; // stream at current cursor
    req.length  = str_len(s);
    req.args[0] = reinterpret_cast<uint64_t>(s);
    req.args[1] = req.length;
    req.args[2] = color_hint;
    (void)ipc::call(EP_DISPLAY, TASK_INIT, req, rep);
}

void print_status_line(uint32_t pid, const char* name, bool ok) {
    char num[16];
    u32_to_dec(pid, num, sizeof(num));

    out_both("(pid ", 0);
    out_both(num, 0);
    out_both(") ", 0);
    out_both(name, 0);
    out_both(" ", 0);
    out_both(ok ? "[OK]\n" : "[FAIL]\n", ok ? 1 : 2);
}

} // namespace

bool boot_and_verify() {
    g_count = 0;

    const uint32_t conf_id = vfs::resolve("/core/hrc.conf", vfs::get_root());
    const vfs::Node* node  = vfs::get_node(conf_id);
    if (node == nullptr || node->type != vfs::NodeType::File || node->size == 0) {
        print_status_line(0, "hrc.conf", false);
        out_both("hrc FATAL: missing /core/hrc.conf - system halted.\n", 2);
        return false;
    }

    const char* p   = node->data;
    const char* end = node->data + node->size;
    bool all_ok     = true;

    while (p < end) {
        // Skip leading whitespace/newlines
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
            ++p;
        }
        if (p >= end) break;

        // Skip comments
        if (*p == '#') {
            while (p < end && *p != '\n') ++p;
            continue;
        }

        // Parse "<name> = <pid>"
        char name[32];
        uint32_t ni = 0;
        while (p < end && *p != ' ' && *p != '\t' && *p != '=' && *p != '\n' && *p != '\r') {
            if (ni + 1 < sizeof(name)) {
                name[ni++] = *p;
            }
            ++p;
        }
        name[ni] = '\0';

        while (p < end && (*p == ' ' || *p == '\t')) ++p;

        if (ni == 0 || p >= end || *p != '=') {
            print_status_line(0, ni > 0 ? name : "syntax_err", false);
            all_ok = false;
            break;
        }
        ++p; // skip '='

        while (p < end && (*p == ' ' || *p == '\t')) ++p;

        if (p >= end || *p < '0' || *p > '9') {
            print_status_line(0, name, false);
            all_ok = false;
            break;
        }

        uint32_t pid = 0;
        while (p < end && *p >= '0' && *p <= '9') {
            pid = pid * 10 + static_cast<uint32_t>(*p - '0');
            ++p;
        }

        // Trailing characters on same line must be whitespace or comment
        while (p < end && (*p == ' ' || *p == '\t')) ++p;
        if (p < end && *p != '\n' && *p != '\r' && *p != '#') {
            print_status_line(pid, name, false);
            all_ok = false;
            break;
        }
        while (p < end && *p != '\n') ++p;

        const bool valid_srv = is_known_service(name) && g_count < MAX_HRC_SERVICES;
        if (valid_srv) {
            ServiceEntry& e = g_services[g_count++];
            for (uint32_t i = 0; i < sizeof(e.name); ++i) e.name[i] = name[i];
            e.pid = pid;
            e.ok  = true;
            print_status_line(pid, name, true);
        } else {
            print_status_line(pid, name, false);
            all_ok = false;
            break;
        }
    }

    if (!all_ok || g_count == 0) {
        out_both("hrc FATAL: invalid /core/hrc.conf - system halted.\n", 2);
        return false;
    }

    return true;
}

uint32_t service_count() { return g_count; }

const ServiceEntry* get_service(uint32_t index) {
    return (index < g_count) ? &g_services[index] : nullptr;
}

} // namespace hudson::services::hrc
