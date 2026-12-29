#include "gop_server.hpp"
#include "../kernel/framebuffer.hpp"

namespace hudson::services::gop_srv {

void init(const FramebufferInfo& info) {
    fb::init(info);
}

void handle_ipc(const Message& req, Message& rep) {
    rep.sender = TASK_DISPLAY;
    rep.length = 0;

    switch (req.tag) {
        case OP_CLEAR: {
            const uint8_t r = static_cast<uint8_t>((req.args[0] >> 16) & 0xFFu);
            const uint8_t g = static_cast<uint8_t>((req.args[0] >> 8) & 0xFFu);
            const uint8_t b = static_cast<uint8_t>(req.args[0] & 0xFFu);
            fb::clear(r, g, b);
            rep.tag = OP_OK;
            break;
        }

        case OP_WRITE_STR: {
            const uint32_t x = unpack_hi(req.flags);
            const uint32_t y = unpack_lo(req.flags);
            const char* str  = reinterpret_cast<const char*>(req.args);
            fb::draw_text(x, y, str, 0xFF, 0xFF, 0xFF, 2);
            rep.tag = OP_OK;
            break;
        }

        case OP_WRITE_PTR: {
            const uint32_t x   = unpack_hi(req.flags);
            const uint32_t y   = unpack_lo(req.flags);
            const char* str    = reinterpret_cast<const char*>(req.args[0]);
            const uint64_t sty = req.args[2];
            const uint8_t r    = sty != 0 ? static_cast<uint8_t>((sty >> 16) & 0xFFu) : 0xFFu;
            const uint8_t g    = sty != 0 ? static_cast<uint8_t>((sty >> 8) & 0xFFu) : 0xFFu;
            const uint8_t b    = sty != 0 ? static_cast<uint8_t>(sty & 0xFFu) : 0xFFu;
            const uint32_t sc  = sty != 0 ? static_cast<uint32_t>((sty >> 24) & 0xFFu) : 2u;
            if (str != nullptr) {
                fb::draw_text(x, y, str, r, g, b, sc > 0 ? sc : 2u);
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

} // namespace hudson::services::gop_srv
