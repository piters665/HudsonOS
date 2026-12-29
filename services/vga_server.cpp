#include "vga_server.hpp"
#include "../kernel/vga.hpp"

namespace hudson::services::vga_srv {

void init(uint64_t base_addr) {
    vga::init(base_addr != 0 ? base_addr : 0xB8000);
}

void handle_ipc(const Message& req, Message& rep) {
    rep.sender = TASK_DISPLAY;
    rep.length = 0;

    switch (req.tag) {
        case OP_INIT:
            init(req.args[0]);
            rep.tag = OP_OK;
            break;

        case OP_CLEAR: {
            const auto fg = static_cast<vga::Color>(req.args[0] & 0x0Fu);
            const auto bg = static_cast<vga::Color>((req.args[0] >> 8) & 0x0Fu);
            vga::clear(fg, bg);
            rep.tag = OP_OK;
            break;
        }

        case OP_WRITE_STR: {
            const uint32_t col = unpack_hi(req.flags);
            const uint32_t row = unpack_lo(req.flags);
            const char* str    = reinterpret_cast<const char*>(req.args);
            vga::write_at(col, row, str, vga::Color::White, vga::Color::Blue);
            rep.tag = OP_OK;
            break;
        }

        case OP_WRITE_PTR: {
            const uint32_t col = unpack_hi(req.flags);
            const uint32_t row = unpack_lo(req.flags);
            const char* str    = reinterpret_cast<const char*>(req.args[0]);
            const uint64_t clr = req.args[2];
            const auto fg      = clr != 0 ? static_cast<vga::Color>(clr & 0x0Fu) : vga::Color::LightGray;
            const auto bg      = clr != 0 ? static_cast<vga::Color>((clr >> 8) & 0x0Fu) : vga::Color::Blue;
            if (str != nullptr) {
                vga::write_at(col, row, str, fg, bg);
                rep.tag = OP_OK;
            } else {
                rep.tag = OP_ERR;
            }
            break;
        }

        default:
            rep.tag = OP_ERR;
            break;
    }
}

} // namespace hudson::services::vga_srv
