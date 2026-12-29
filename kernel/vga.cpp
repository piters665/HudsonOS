#include "vga.hpp"
#include "io.hpp"

namespace hudson::vga {

namespace {
constexpr uint32_t WIDTH  = 80;
constexpr uint32_t HEIGHT = 25;

volatile uint16_t* g_buffer = reinterpret_cast<volatile uint16_t*>(0xB8000);
uint32_t g_col = 0;
uint32_t g_row = 0;
Color    g_fg  = Color::LightGray;
Color    g_bg  = Color::Blue;

void update_hw_cursor() {
    const uint16_t pos = static_cast<uint16_t>(g_row * WIDTH + g_col);
    io::outb(0x3D4, 0x0F);
    io::outb(0x3D5, static_cast<uint8_t>(pos & 0xFFu));
    io::outb(0x3D4, 0x0E);
    io::outb(0x3D5, static_cast<uint8_t>((pos >> 8) & 0xFFu));
}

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
        const uint16_t blank = (static_cast<uint16_t>(make_attr(g_fg, g_bg)) << 8) | ' ';
        for (uint32_t c = 0; c < WIDTH; ++c) {
            g_buffer[(HEIGHT - 1) * WIDTH + c] = blank;
        }
    }
    update_hw_cursor();
}
} // namespace

void init(uint64_t base_addr) {
    g_buffer = reinterpret_cast<volatile uint16_t*>(base_addr);
    g_col = 0;
    g_row = 0;
    g_fg  = Color::LightGray;
    g_bg  = Color::Blue;
    update_hw_cursor();
}

void clear(Color fg, Color bg) {
    g_fg = fg;
    g_bg = bg;
    const uint16_t blank = (static_cast<uint16_t>(make_attr(fg, bg)) << 8) | ' ';
    for (uint32_t i = 0; i < WIDTH * HEIGHT; ++i) {
        g_buffer[i] = blank;
    }
    g_col = 0;
    g_row = 0;
    update_hw_cursor();
}

void write_at(uint32_t col, uint32_t row, const char* str, Color fg, Color bg) {
    const uint8_t attr = make_attr(fg, bg);
    uint32_t c = col;
    while (*str != '\0' && c < WIDTH) {
        put_entry(c++, row, *str++, attr);
    }
}

void set_cursor(uint32_t col, uint32_t row) {
    g_col = (col < WIDTH) ? col : 0;
    g_row = (row < HEIGHT) ? row : HEIGHT - 1;
    update_hw_cursor();
}

void put_char(char c, Color fg, Color bg) {
    const uint8_t attr = make_attr(fg, bg);
    if (c == '\n') {
        new_line();
        return;
    }
    if (c == '\r') {
        g_col = 0;
        update_hw_cursor();
        return;
    }
    if (c == '\b') {
        if (g_col > 0) {
            --g_col;
        } else if (g_row > 0) {
            --g_row;
            g_col = WIDTH - 1;
        }
        put_entry(g_col, g_row, ' ', attr);
        update_hw_cursor();
        return;
    }
    if (c == '\t') {
        for (int i = 0; i < 4; ++i) {
            put_char(' ', fg, bg);
        }
        return;
    }
    put_entry(g_col++, g_row, c, attr);
    if (g_col >= WIDTH) {
        new_line();
    } else {
        update_hw_cursor();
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
            update_hw_cursor();
            continue;
        }
        put_entry(g_col++, g_row, ch, attr);
        if (g_col >= WIDTH) {
            new_line();
        }
    }
    update_hw_cursor();
}

} // namespace hudson::vga
