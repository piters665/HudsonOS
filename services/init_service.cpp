#include "init_service.hpp"
#include "gop_server.hpp"
#include "vga_server.hpp"
#include "../kernel/vga.hpp"

namespace hudson::services::init_srv {

namespace {

void u64_to_dec(uint64_t val, char* buf, uint32_t buf_size) {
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
    uint32_t out = 0;
    while (n > 0 && out + 1 < buf_size) {
        buf[out++] = tmp[--n];
    }
    buf[out] = '\0';
}

void serial_line(const char* s) {
    (void)ipc::call_write_str(EP_SERIAL, TASK_INIT, s);
    (void)ipc::call_write_str(EP_SERIAL, TASK_INIT, "\n");
}

void build_bench_line(const ipc::BenchmarkResult& bench, char* out, uint32_t out_size) {
    const char* prefix = "Fast IPC: ";
    const char* suffix = " cycles/call (64B msg)";
    char num[24];
    u64_to_dec(bench.cycles_per_call, num, sizeof(num));

    uint32_t i = 0;
    for (const char* p = prefix; *p != '\0' && i + 1 < out_size; ++p) out[i++] = *p;
    for (const char* p = num;    *p != '\0' && i + 1 < out_size; ++p) out[i++] = *p;
    for (const char* p = suffix; *p != '\0' && i + 1 < out_size; ++p) out[i++] = *p;
    out[i] = '\0';
}

} // namespace

void run(const boot::DetectedFirmware& fw, const ipc::BenchmarkResult& bench) {
    char bench_line[80];
    build_bench_line(bench, bench_line, sizeof(bench_line));

    // Also verify async lock-free ring buffer IPC round-trip
    Message async_msg{};
    async_msg.sender = TASK_INIT;
    async_msg.tag    = OP_PING;
    async_msg.length = sizeof(uint64_t);
    async_msg.args[0] = 0x48554453ULL;
    const bool async_ok =
        (ipc::send_async(EP_BENCH, async_msg) == ipc::Status::Ok) &&
        (ipc::recv_async(EP_BENCH, async_msg) == ipc::Status::Ok) &&
        (async_msg.args[0] == 0x48554453ULL);

    // 1. Send messages to Serial Server over IPC
    serial_line("");
    serial_line("==========================================");
    serial_line("Hello World!");
    serial_line("HudsonOS x86_64 Microkernel");
    (void)ipc::call_write_str(EP_SERIAL, TASK_INIT, "Firmware: ");
    serial_line(fw.name);
    (void)ipc::call_write_str(EP_SERIAL, TASK_INIT, "Detect  : ");
    serial_line(fw.reason);
    (void)ipc::call_write_str(EP_SERIAL, TASK_INIT, "Display : ");
    serial_line(fw.display);
    serial_line(bench_line);
    serial_line(async_ok ? "Async IPC ring: OK" : "Async IPC ring: FAIL");
    serial_line("==========================================");

    // 2. Send messages to auto-selected Display Server over IPC
    Message clear_req{};
    Message clear_rep{};
    clear_req.tag = OP_CLEAR;

    if (fw.is_uefi && fw.has_gop) {
        clear_req.args[0] = (0x10u << 16) | (0x18u << 8) | 0x28u;
        (void)ipc::call(EP_DISPLAY, TASK_INIT, clear_req, clear_rep);

        (void)ipc::call_write_str(EP_DISPLAY, TASK_INIT, "Hello World!",
                                  pack_u16_pair(48, 48), gop_srv::pack_gop_style(0xFF, 0xFF, 0xFF, 4));
        (void)ipc::call_write_str(EP_DISPLAY, TASK_INIT, "HudsonOS x86_64 Microkernel",
                                  pack_u16_pair(48, 108), gop_srv::pack_gop_style(0x60, 0xD0, 0xFF, 2));
        (void)ipc::call_write_str(EP_DISPLAY, TASK_INIT, "Firmware: UEFI (auto-detected)",
                                  pack_u16_pair(48, 138), gop_srv::pack_gop_style(0xC0, 0xD0, 0xE0, 2));
        (void)ipc::call_write_str(EP_DISPLAY, TASK_INIT, "Display server: GOP Framebuffer (IPC)",
                                  pack_u16_pair(48, 166), gop_srv::pack_gop_style(0x90, 0xE0, 0x90, 2));
        (void)ipc::call_write_str(EP_DISPLAY, TASK_INIT, bench_line,
                                  pack_u16_pair(48, 194), gop_srv::pack_gop_style(0xFF, 0xD8, 0x70, 2));
        (void)ipc::call_write_str(EP_DISPLAY, TASK_INIT,
                                  async_ok ? "Async lock-free IPC ring: OK" : "Async lock-free IPC ring: FAIL",
                                  pack_u16_pair(48, 222), gop_srv::pack_gop_style(0x90, 0xE0, 0x90, 2));
    } else {
        const uint8_t bg = static_cast<uint8_t>(vga::Color::Blue);
        clear_req.args[0] = vga_srv::pack_vga_colors(static_cast<uint8_t>(vga::Color::LightGray), bg);
        (void)ipc::call(EP_DISPLAY, TASK_INIT, clear_req, clear_rep);

        (void)ipc::call_write_str(EP_DISPLAY, TASK_INIT, "Hello World!",
                                  pack_u16_pair(4, 2), vga_srv::pack_vga_colors(static_cast<uint8_t>(vga::Color::White), bg));
        (void)ipc::call_write_str(EP_DISPLAY, TASK_INIT, "HudsonOS x86_64 Microkernel",
                                  pack_u16_pair(4, 4), vga_srv::pack_vga_colors(static_cast<uint8_t>(vga::Color::LightCyan), bg));
        (void)ipc::call_write_str(EP_DISPLAY, TASK_INIT, "Firmware: BIOS (auto-detected)",
                                  pack_u16_pair(4, 6), vga_srv::pack_vga_colors(static_cast<uint8_t>(vga::Color::LightGray), bg));
        (void)ipc::call_write_str(EP_DISPLAY, TASK_INIT, "Display server: VGA 0xB8000 (IPC)",
                                  pack_u16_pair(4, 7), vga_srv::pack_vga_colors(static_cast<uint8_t>(vga::Color::LightGreen), bg));
        (void)ipc::call_write_str(EP_DISPLAY, TASK_INIT, bench_line,
                                  pack_u16_pair(4, 9), vga_srv::pack_vga_colors(static_cast<uint8_t>(vga::Color::Yellow), bg));
        (void)ipc::call_write_str(EP_DISPLAY, TASK_INIT,
                                  async_ok ? "Async lock-free IPC ring: OK" : "Async lock-free IPC ring: FAIL",
                                  pack_u16_pair(4, 10), vga_srv::pack_vga_colors(static_cast<uint8_t>(vga::Color::LightGreen), bg));
    }
}

} // namespace hudson::services::init_srv
