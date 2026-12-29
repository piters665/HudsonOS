#include "serial.hpp"
#include "io.hpp"

namespace hudson::serial {

namespace {
constexpr uint16_t COM1 = 0x3F8;
} // namespace

void init() {
    io::outb(COM1 + 1, 0x00); // Disable interrupts
    io::outb(COM1 + 3, 0x80); // Enable DLAB (set baud rate divisor)
    io::outb(COM1 + 0, 0x03); // Divisor 3 (38400 baud) lo byte
    io::outb(COM1 + 1, 0x00); // Divisor hi byte
    io::outb(COM1 + 3, 0x03); // 8 bits, no parity, one stop bit
    io::outb(COM1 + 2, 0xC7); // Enable FIFO, clear them, 14-byte threshold
    io::outb(COM1 + 4, 0x0B); // IRQs enabled, RTS/DSR set
}

void write_char(char c) {
    if (c == '\n') {
        write_char('\r');
    }
    while ((io::inb(COM1 + 5) & 0x20) == 0) {
    }
    io::outb(COM1, static_cast<uint8_t>(c));
}

void write(const char* str) {
    while (*str != '\0') {
        write_char(*str++);
    }
}

} // namespace hudson::serial
