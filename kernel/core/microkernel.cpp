#include "microkernel.hpp"
#include "boot_detect.hpp"
#include "ipc.hpp"
#include "../../services/gop_server.hpp"
#include "../../services/init_service.hpp"
#include "../../services/keyboard_server.hpp"
#include "../../services/serial_server.hpp"
#include "../../services/vga_server.hpp"

namespace hudson::microkernel {

namespace {

// Minimal echo server used to benchmark fast-path synchronous IPC latency
void bench_echo_handler(const Message& req, Message& rep) {
    rep.sender  = TASK_BENCH;
    rep.tag     = OP_PONG;
    rep.length  = req.length;
    rep.flags   = req.flags;
    rep.args[0] = req.args[0];
}

} // namespace

[[noreturn]] void start(const BootInfo* info) {
    // 1. Automatically detect BIOS vs UEFI firmware and display backend
    const boot::DetectedFirmware fw = boot::detect_firmware(info);

    // 2. Initialize fast message-passing IPC subsystem
    ipc::init();

    // 3. Register isolated services as IPC endpoints
    services::serial_srv::init();
    (void)ipc::register_endpoint(EP_SERIAL, TASK_SERIAL, &services::serial_srv::handle_ipc, "serial_srv");

    if (fw.is_uefi && fw.has_gop) {
        services::gop_srv::init(info->framebuffer);
        (void)ipc::register_endpoint(EP_DISPLAY, TASK_DISPLAY, &services::gop_srv::handle_ipc, "gop_srv");
    } else {
        const uint64_t vga_base = (fw.boot_info_valid && info->vga_text_base != 0)
                                      ? info->vga_text_base
                                      : 0xB8000;
        services::vga_srv::init(vga_base);
        (void)ipc::register_endpoint(EP_DISPLAY, TASK_DISPLAY, &services::vga_srv::handle_ipc, "vga_srv");
    }

    (void)ipc::register_endpoint(EP_BENCH, TASK_BENCH, &bench_echo_handler, "bench_srv");

    services::keyboard_srv::init();
    (void)ipc::register_endpoint(EP_KEYBOARD, TASK_KEYBOARD, &services::keyboard_srv::handle_ipc, "keyboard_srv");

    // 4. Measure fast-path IPC round-trip latency (RDTSC)
    const ipc::BenchmarkResult bench = ipc::benchmark(EP_BENCH, 10000);

    // 5. Run init task (communicates strictly over IPC)
    services::init_srv::run(fw, bench);

    for (;;) {
        asm volatile("cli; hlt");
    }
}

} // namespace hudson::microkernel
