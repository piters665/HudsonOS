#include "vga.hpp"

namespace hudson::vga {

namespace {
constexpr uint32_t WIDTH  = 80;
constexpr uint32_t HEIGHT = 25;

volatile uint16_t* g_buffer = reinterpret_cast<volatile uint16_t*>(0xB8000);
uint32_t g_col = 0;
uint32_t g_row = 0;

void put_entry(uint32_t col, uint32_t row, char c, uint8_t attr) {
    if (col >= WIDTH || row >= HEIGHT) {
        return;
    }
    g_buffer[row * WIDTH + col] = (static_cast<uint16_t>(attr) << 8) | static_cast<uint8_t>(c);
}

void new_line() {
    g_col = 0;
    if (g_row + 1 < HEIGHT) {
        ++g_row;
    } else {
        for (uint32_t r = 1; r < HEIGHT; ++r) {
            for (uint32_t c = 0; c < WIDTH; ++c) {
                g_buffer[(r - 1) * WIDTH + c] = g_buffer[r * WIDTH + c];
            }
        }
        const uint16_t blank = (static_cast<uint16_t>(make_attr(Color::LightGray, Color::Black)) << 8) | ' ';
        for (uint32_t c = 0; c < WIDTH; ++c) {
            g_buffer[(HEIGHT - 1) * WIDTH + c] = blank;
        }
    }
}
} // namespace

void init(uint64_t base_addr) {
    g_buffer = reinterpret_cast<volatile uint16_t*>(base_addr);
    g_col = 0;
    g_row = 0;
}

void clear(Color fg, Color bg) {
    const uint16_t blank = (static_cast<uint16_t>(make_attr(fg, bg)) << 8) | ' ';
    for (uint32_t i = 0; i < WIDTH * HEIGHT; ++i) {
        g_buffer[i] = blank;
    }
    g_col = 0;
    g_row = 0;
}

void write_at(uint32_t col, uint32_t row, const char* str, Color fg, Color bg) {
    const uint8_t attr = make_attr(fg, bg);
    uint32_t c = col;
    while (*str != '\0' && c < WIDTH) {
        put_entry(c++, row, *str++, attr);
    }
}

void write(const char* str, Color fg, Color bg) {
    const uint8_t attr = make_attr(fg, bg);
    while (*str != '\0') {
        const char ch = *str++;
        if (ch == '\n') {
            new_line();
            continue;
        }
        if (ch == '\r') {
            g_col = 0;
            continue;
        }
        put_entry(g_col++, g_row, ch, attr);
        if (g_col >= WIDTH) {
            new_line();
        }
    }
}

} // namespace hudson::vga
