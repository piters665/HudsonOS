#include "py/mpconfig.h"
#include "py/mphal.h"
#include "hudson_bridge.h"

int mp_hal_stdin_rx_chr(void) {
    return hudson_mp_read_char();
}

mp_uint_t mp_hal_stdout_tx_strn(const char* str, size_t len) {
    hudson_mp_write(str, len);
    return len;
}

void mp_hal_stdout_tx_strn_cooked(const char* str, size_t len) {
    hudson_mp_write(str, len);
}

void mp_hal_delay_ms(mp_uint_t ms) {
    for (mp_uint_t i = 0; i < ms * 1000; ++i) {
        __asm__ volatile("pause");
    }
}

void mp_hal_delay_us(mp_uint_t us) {
    for (mp_uint_t i = 0; i < us; ++i) {
        __asm__ volatile("pause");
    }
}

mp_uint_t mp_hal_ticks_ms(void) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (mp_uint_t)((((uint64_t)hi << 32) | lo) / 2000000ULL);
}

mp_uint_t mp_hal_ticks_us(void) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (mp_uint_t)((((uint64_t)hi << 32) | lo) / 2000ULL);
}

mp_uint_t mp_hal_ticks_cpu(void) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (mp_uint_t)(((uint64_t)hi << 32) | lo);
}
