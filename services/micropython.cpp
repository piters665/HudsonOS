#include "micropython.hpp"
#include "../kernel/core/ipc.hpp"
#include "../kernel/core/types.hpp"
#include "../kernel/keyboard.hpp"
#include "../kernel/usb_ehci.hpp"
#include "../kernel/vfs.hpp"
#include "../mpy_port/hudson_bridge.h"
#include "hrc.hpp"

namespace hudson::services::micropython {

namespace {
boot::DetectedFirmware g_fw{};
ipc::BenchmarkResult   g_bench{};

void out_char(char ch) {
    Message req{};
    Message rep{};
    req.tag     = OP_PUT_CHAR;
    req.args[0] = static_cast<uint64_t>(static_cast<uint8_t>(ch));
    (void)ipc::call(EP_DISPLAY, TASK_INIT, req, rep);
    (void)ipc::call(EP_SERIAL, TASK_INIT, req, rep);
}
} // namespace

void set_context(const boot::DetectedFirmware& fw, const ipc::BenchmarkResult& bench) {
    g_fw    = fw;
    g_bench = bench;
}

bool run_source(const char* source, uint32_t length) {
    return hudson_mp_run_source(source, static_cast<size_t>(length)) == 0;
}

} // namespace hudson::services::micropython

// ============================================================================
// C bridge functions called by real MicroPython (mpy_port/)
// ============================================================================
extern "C" {

void hudson_mp_write(const char* str, size_t len) {
    using namespace hudson;
    char chunk[129];
    size_t pos = 0;
    while (pos < len) {
        size_t n = 0;
        while (pos < len && n < 128) {
            const char ch = str[pos++];
            if (ch == '\r') continue;
            chunk[n++] = ch;
        }
        chunk[n] = '\0';
        if (n > 0) {
            (void)ipc::call_write_str(EP_SERIAL, TASK_INIT, chunk);
            Message req{};
            Message rep{};
            req.tag     = OP_WRITE_PTR;
            req.flags   = 0xFFFFFFFFu;
            req.length  = static_cast<uint32_t>(n);
            req.args[0] = reinterpret_cast<uint64_t>(chunk);
            req.args[1] = n;
            req.args[2] = 0;
            (void)ipc::call(EP_DISPLAY, TASK_INIT, req, rep);
        }
    }
}

int hudson_mp_read_char(void) {
    using namespace hudson;
    Message poll_req{};
    Message poll_rep{};
    poll_req.tag = OP_POLL_CHAR;
    for (;;) {
        if (ipc::call(EP_KEYBOARD, TASK_INIT, poll_req, poll_rep) == ipc::Status::Ok &&
            poll_rep.tag == OP_CHAR) {
            const int key = static_cast<int>(poll_rep.args[0]);
            if (key == '\n') {
                services::micropython::out_char('\n');
                return '\r';
            }
            if (key >= 0 && key < 128) {
                return key;
            }
        } else {
            asm volatile("pause");
        }
    }
}

int hudson_vfs_list(const char* path, char* out_names, size_t max_entries, size_t name_stride) {
    using namespace hudson;
    const uint32_t target = (path != nullptr && path[0] != '\0')
                                ? vfs::resolve(path, vfs::get_cwd())
                                : vfs::get_cwd();
    const vfs::Node* dir = vfs::get_node(target);
    if (dir == nullptr || dir->type != vfs::NodeType::Dir) {
        return -1;
    }

    uint32_t idx = 0;
    size_t count = 0;
    while (count < max_entries) {
        const uint32_t cid = vfs::next_child(target, idx);
        if (cid == vfs::INVALID_NODE) break;
        const vfs::Node* child = vfs::get_node(cid);
        if (child != nullptr) {
            char* dst = out_names + count * name_stride;
            size_t i = 0;
            while (i + 1 < name_stride && child->name[i] != '\0') {
                dst[i] = child->name[i];
                ++i;
            }
            dst[i] = '\0';
            ++count;
        }
        idx = cid + 1;
    }
    return static_cast<int>(count);
}

int hudson_vfs_getcwd(char* out, size_t out_size) {
    hudson::vfs::get_abs_path(hudson::vfs::get_cwd(), out, static_cast<uint32_t>(out_size));
    return 0;
}

int hudson_vfs_chdir(const char* path) {
    return hudson::vfs::set_cwd(path) ? 0 : -1;
}

int hudson_vfs_mkdir(const char* path) {
    return (hudson::vfs::create_dir(path, hudson::vfs::get_cwd()) != hudson::vfs::INVALID_NODE) ? 0 : -1;
}

int hudson_vfs_remove(const char* path) {
    return hudson::vfs::remove_node(path, hudson::vfs::get_cwd()) ? 0 : -1;
}

int hudson_vfs_exists(const char* path) {
    const uint32_t id = hudson::vfs::resolve(path, hudson::vfs::get_cwd());
    return (hudson::vfs::get_node(id) != nullptr) ? 1 : 0;
}

int hudson_vfs_is_dir(const char* path) {
    const uint32_t id = hudson::vfs::resolve(path, hudson::vfs::get_cwd());
    const auto* n = hudson::vfs::get_node(id);
    return (n != nullptr && n->type == hudson::vfs::NodeType::Dir) ? 1 : 0;
}

const char* hudson_vfs_read(const char* path, size_t* out_len) {
    const uint32_t id = hudson::vfs::resolve(path, hudson::vfs::get_cwd());
    const auto* n = hudson::vfs::get_node(id);
    if (n == nullptr || n->type != hudson::vfs::NodeType::File) {
        return nullptr;
    }
    if (out_len != nullptr) {
        *out_len = n->size;
    }
    return n->data;
}

int hudson_vfs_write(const char* path, const char* data, size_t len) {
    uint32_t id = hudson::vfs::resolve(path, hudson::vfs::get_cwd());
    if (id == hudson::vfs::INVALID_NODE) {
        id = hudson::vfs::create_file(path, hudson::vfs::get_cwd());
    }
    return hudson::vfs::write_file(id, data, static_cast<uint32_t>(len)) ? 0 : -1;
}

const char* hudson_sys_fw_name(void) {
    return hudson::services::micropython::g_fw.name ? hudson::services::micropython::g_fw.name : "UNKNOWN";
}

const char* hudson_sys_fw_display(void) {
    return hudson::services::micropython::g_fw.display ? hudson::services::micropython::g_fw.display : "NONE";
}

const char* hudson_sys_fw_reason(void) {
    return hudson::services::micropython::g_fw.reason ? hudson::services::micropython::g_fw.reason : "";
}

const char* hudson_sys_kb_source(void) {
    return hudson::keyboard::source_name(hudson::keyboard::last_source());
}

int hudson_sys_usb_ehci_ready(void) {
    return hudson::usb::get_status().controller_ready ? 1 : 0;
}

int hudson_sys_usb_kbd_connected(void) {
    return hudson::usb::get_status().keyboard_connected ? 1 : 0;
}

uint64_t hudson_sys_ipc_cycles(void) {
    return hudson::services::micropython::g_bench.cycles_per_call;
}

int hudson_sys_service_count(void) {
    return static_cast<int>(hudson::services::hrc::service_count());
}

int hudson_sys_service_info(int index, uint32_t* out_pid, const char** out_name, int* out_ok) {
    if (index < 0) return -1;
    const auto* e = hudson::services::hrc::get_service(static_cast<uint32_t>(index));
    if (e == nullptr) return -1;
    if (out_pid)  *out_pid  = e->pid;
    if (out_name) *out_name = e->name;
    if (out_ok)   *out_ok   = e->ok ? 1 : 0;
    return 0;
}

const char* hudson_sys_uname(void) {
    return "HudsonOS alpha 0.2.0.1 x86_64 Microkernel";
}

} // extern "C"
