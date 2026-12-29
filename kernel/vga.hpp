#pragma once

#include <cstdint>

namespace hudson::vga {

enum class Color : uint8_t {
    Black       = 0,
    Blue        = 1,
    Green       = 2,
    Cyan        = 3,
    Red         = 4,
    Magenta     = 5,
    Brown       = 6,
    LightGray   = 7,
    DarkGray    = 8,
    LightBlue   = 9,
    LightGreen  = 10,
    LightCyan   = 11,
    LightRed    = 12,
    Pink        = 13,
    Yellow      = 14,
    White       = 15,
};

constexpr uint8_t make_attr(Color fg, Color bg) {
    return static_cast<uint8_t>((static_cast<uint8_t>(bg) << 4) | static_cast<uint8_t>(fg));
}

void init(uint64_t base_addr);
void clear(Color fg = Color::LightGray, Color bg = Color::Black);
void write_at(uint32_t col, uint32_t row, const char* str, Color fg, Color bg = Color::Black);
void write(const char* str, Color fg = Color::LightGray, Color bg = Color::Black);
void put_char(char c, Color fg = Color::White, Color bg = Color::Blue);
void set_cursor(uint32_t col, uint32_t row);

} // namespace hudson::vga
