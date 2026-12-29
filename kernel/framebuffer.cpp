#include "framebuffer.hpp"
#include "font8x16.hpp"

namespace hudson::fb {

namespace {
FramebufferInfo g_info{};
volatile uint8_t* g_base = nullptr;

uint32_t pack_color(uint8_t r, uint8_t g, uint8_t b) {
    return (static_cast<uint32_t>(r) << g_info.red_shift) |
           (static_cast<uint32_t>(g) << g_info.green_shift) |
           (static_cast<uint32_t>(b) << g_info.blue_shift);
}

void put_pixel(uint32_t x, uint32_t y, uint32_t color) {
    if (x >= g_info.width || y >= g_info.height) {
        return;
    }
    auto* row = reinterpret_cast<volatile uint32_t*>(g_base + y * g_info.pitch);
    row[x] = color;
}

void draw_char(uint32_t x, uint32_t y, char c, uint32_t color, uint32_t scale) {
    const uint8_t* glyph = font::get_glyph(c);
    for (uint32_t row = 0; row < font::GLYPH_HEIGHT; ++row) {
        const uint8_t bits = glyph[row];
        for (uint32_t col = 0; col < font::GLYPH_WIDTH; ++col) {
            if ((bits & (0x80u >> col)) != 0) {
                for (uint32_t sy = 0; sy < scale; ++sy) {
                    for (uint32_t sx = 0; sx < scale; ++sx) {
                        put_pixel(x + col * scale + sx, y + row * scale + sy, color);
                    }
                }
            }
        }
    }
}
} // namespace

void init(const FramebufferInfo& info) {
    g_info = info;
    g_base = reinterpret_cast<volatile uint8_t*>(info.address);
}

bool is_available() {
    return g_base != nullptr && g_info.width > 0 && g_info.height > 0 && g_info.bpp == 32;
}

uint32_t width() { return g_info.width; }
uint32_t height() { return g_info.height; }

void fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint8_t r, uint8_t g, uint8_t b) {
    if (!is_available()) {
        return;
    }
    const uint32_t color = pack_color(r, g, b);
    for (uint32_t py = y; py < y + h && py < g_info.height; ++py) {
        auto* row = reinterpret_cast<volatile uint32_t*>(g_base + py * g_info.pitch);
        for (uint32_t px = x; px < x + w && px < g_info.width; ++px) {
            row[px] = color;
        }
    }
}

void draw_char_cell(uint32_t x, uint32_t y, char c, uint8_t r, uint8_t g, uint8_t b, uint32_t scale) {
    if (!is_available()) {
        return;
    }
    draw_char(x, y, c, pack_color(r, g, b), scale);
}

void clear(uint8_t r, uint8_t g, uint8_t b) {
    if (!is_available()) {
        return;
    }
    const uint32_t color = pack_color(r, g, b);
    for (uint32_t y = 0; y < g_info.height; ++y) {
        auto* row = reinterpret_cast<volatile uint32_t*>(g_base + y * g_info.pitch);
        for (uint32_t x = 0; x < g_info.width; ++x) {
            row[x] = color;
        }
    }
}

void draw_text(uint32_t x, uint32_t y, const char* str, uint8_t r, uint8_t g, uint8_t b, uint32_t scale) {
    if (!is_available()) {
        return;
    }
    const uint32_t color = pack_color(r, g, b);
    const uint32_t advance = (font::GLYPH_WIDTH + 1) * scale;
    uint32_t cx = x;
    while (*str != '\0') {
        if (*str == '\n') {
            cx = x;
            y += (font::GLYPH_HEIGHT + 2) * scale;
            ++str;
            continue;
        }
        draw_char(cx, y, *str++, color, scale);
        cx += advance;
    }
}

} // namespace hudson::fb
