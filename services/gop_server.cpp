#include "gop_server.hpp"
#include "../kernel/framebuffer.hpp"

namespace hudson::services::gop_srv {

namespace {

constexpr uint32_t TERM_START_X = 24;
constexpr uint32_t TERM_START_Y = 24;
constexpr uint32_t TERM_SCALE   = 2;
constexpr uint32_t CELL_W       = 9 * TERM_SCALE;  // 18 px
constexpr uint32_t CELL_H       = 10 * TERM_SCALE; // 20 px

constexpr uint8_t BG_R = 0x10;
constexpr uint8_t BG_G = 0x18;
constexpr uint8_t BG_B = 0x28;

uint32_t g_cursor_x = TERM_START_X;
uint32_t g_cursor_y = TERM_START_Y;

void erase_cursor() {
    fb::fill_rect(g_cursor_x, g_cursor_y, 8 * TERM_SCALE, 8 * TERM_SCALE, BG_R, BG_G, BG_B);
}

void draw_cursor() {
    fb::fill_rect(g_cursor_x, g_cursor_y + 7 * TERM_SCALE, 8 * TERM_SCALE, TERM_SCALE, 0xFF, 0xFF, 0xFF);
}

void terminal_newline() {
    g_cursor_x = TERM_START_X;
    g_cursor_y += CELL_H;
    if (g_cursor_y + CELL_H >= fb::height()) {
        fb::clear(BG_R, BG_G, BG_B);
        g_cursor_y = TERM_START_Y;
    }
}

void terminal_put_char(char ch, uint8_t r = 0xFF, uint8_t g = 0xFF, uint8_t b = 0xFF) {
    erase_cursor();

    if (ch == '\n') {
        terminal_newline();
        draw_cursor();
        return;
    }

    if (ch == '\b') {
        if (g_cursor_x >= TERM_START_X + CELL_W) {
            g_cursor_x -= CELL_W;
            erase_cursor();
        }
        draw_cursor();
        return;
    }

    if (ch == '\t') {
        for (int i = 0; i < 4; ++i) {
            terminal_put_char(' ', r, g, b);
        }
        return;
    }

    if (g_cursor_x + CELL_W >= fb::width() - 16) {
        terminal_newline();
    }

    fb::draw_char_cell(g_cursor_x, g_cursor_y, ch, r, g, b, TERM_SCALE);
    g_cursor_x += CELL_W;
    draw_cursor();
}

void terminal_write_str(const char* s, uint64_t color_hint) {
    uint8_t r = 0xE0, g = 0xE8, b = 0xF0;
    if (color_hint == 1)      { r = 0x70; g = 0xF0; b = 0x90; } // OK green
    else if (color_hint == 2) { r = 0xFF; g = 0x68; b = 0x68; } // FAIL red
    else if (color_hint == 3) { r = 0x60; g = 0xD0; b = 0xFF; } // Cyan
    else if (color_hint == 4) { r = 0xFF; g = 0xD8; b = 0x70; } // Yellow

    while (*s != '\0') {
        terminal_put_char(*s++, r, g, b);
    }
}

} // namespace

void init(const FramebufferInfo& info) {
    fb::init(info);
    g_cursor_x = TERM_START_X;
    g_cursor_y = TERM_START_Y;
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
            g_cursor_x = TERM_START_X;
            g_cursor_y = TERM_START_Y;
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
            const char* str    = reinterpret_cast<const char*>(req.args[0]);
            const uint64_t sty = req.args[2];
            if (str == nullptr) {
                rep.tag = OP_ERR;
                break;
            }
            if (req.flags == 0xFFFFFFFFu) {
                terminal_write_str(str, sty);
            } else {
                const uint32_t x   = unpack_hi(req.flags);
                const uint32_t y   = unpack_lo(req.flags);
                const uint8_t r    = sty != 0 ? static_cast<uint8_t>((sty >> 16) & 0xFFu) : 0xFFu;
                const uint8_t g    = sty != 0 ? static_cast<uint8_t>((sty >> 8) & 0xFFu) : 0xFFu;
                const uint8_t b    = sty != 0 ? static_cast<uint8_t>(sty & 0xFFu) : 0xFFu;
                const uint32_t sc  = sty != 0 ? static_cast<uint32_t>((sty >> 24) & 0xFFu) : 2u;
                fb::draw_text(x, y, str, r, g, b, sc > 0 ? sc : 2u);
            }
            rep.tag = OP_OK;
            break;
        }

        case OP_PUT_CHAR: {
            const char ch = static_cast<char>(req.args[0] & 0xFFu);
            terminal_put_char(ch);
            rep.tag = OP_OK;
            break;
        }

        default:
            rep.tag = OP_ERR;
            break;
    }
}

} // namespace hudson::services::gop_srv
