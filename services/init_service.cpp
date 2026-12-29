#include "init_service.hpp"
#include "../kernel/vga.hpp"
#include "../kernel/vfs.hpp"
#include "hrc.hpp"
#include "shell.hpp"
#include "vga_server.hpp"

namespace hudson::services::init_srv {

void run(const boot::DetectedFirmware& fw, const ipc::BenchmarkResult& bench) {
    // 1. Clear display cleanly (no Hello World banner)
    Message clear_req{};
    Message clear_rep{};
    clear_req.tag = OP_CLEAR;
    if (fw.is_uefi && fw.has_gop) {
        clear_req.args[0] = (0x10u << 16) | (0x18u << 8) | 0x28u;
    } else {
        clear_req.args[0] = vga_srv::pack_vga_colors(
            static_cast<uint8_t>(vga::Color::LightGray),
            static_cast<uint8_t>(vga::Color::Blue)
        );
    }
    (void)ipc::call(EP_DISPLAY, TASK_INIT, clear_req, clear_rep);

    // 2. Initialize VFS (/core and /usr)
    vfs::init();

    // 3. Run hrc (/core/hrc.conf). Halt system if missing or invalid.
    if (!hrc::boot_and_verify()) {
        for (;;) {
            asm volatile("cli; hlt");
        }
    }

    // 4. Launch interactive HudsonOS shell
    shell::run(fw, bench);
}

} // namespace hudson::services::init_srv
