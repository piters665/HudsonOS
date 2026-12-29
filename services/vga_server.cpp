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
            const char* str    = reinterpret_cast<const char*>(req.args[0]);
            const uint64_t clr = req.args[2];
            if (str == nullptr) {
                rep.tag = OP_ERR;
                break;
            }
            if (req.flags == 0xFFFFFFFFu) {
                vga::Color fg = vga::Color::LightGray;
                if (clr == 1) fg = vga::Color::LightGreen;
                else if (clr == 2) fg = vga::Color::LightRed;
                else if (clr == 3) fg = vga::Color::LightCyan;
                else if (clr == 4) fg = vga::Color::Yellow;
                vga::write(str, fg, vga::Color::Blue);
            } else {
                const uint32_t col = unpack_hi(req.flags);
                const uint32_t row = unpack_lo(req.flags);
                const auto fg      = clr != 0 ? static_cast<vga::Color>(clr & 0x0Fu) : vga::Color::LightGray;
                const auto bg      = clr != 0 ? static_cast<vga::Color>((clr >> 8) & 0x0Fu) : vga::Color::Blue;
                vga::write_at(col, row, str, fg, bg);
            }
            rep.tag = OP_OK;
            break;
        }

        case OP_PUT_CHAR: {
            const char ch = static_cast<char>(req.args[0] & 0xFFu);
            if (req.flags != 0) {
                vga::set_cursor(unpack_hi(req.flags), unpack_lo(req.flags));
            }
            vga::put_char(ch, vga::Color::White, vga::Color::Blue);
            rep.tag = OP_OK;
            break;
        }

        default:
            rep.tag = OP_ERR;
            break;
    }
}

} // namespace hudson::services::vga_srv
