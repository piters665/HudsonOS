#include <cstddef>
#include <cstdint>

extern "C" void* memcpy(void* dst, const void* src, size_t n) {
    auto* d       = static_cast<uint8_t*>(dst);
    const auto* s = static_cast<const uint8_t*>(src);
    for (size_t i = 0; i < n; ++i) {
        d[i] = s[i];
    }
    return dst;
}

extern "C" void* memset(void* dst, int c, size_t n) {
    auto* d         = static_cast<uint8_t*>(dst);
    const uint8_t v = static_cast<uint8_t>(c);
    for (size_t i = 0; i < n; ++i) {
        d[i] = v;
    }
    return dst;
}

extern "C" void* memmove(void* dst, const void* src, size_t n) {
    auto* d       = static_cast<uint8_t*>(dst);
    const auto* s = static_cast<const uint8_t*>(src);
    if (d < s) {
        for (size_t i = 0; i < n; ++i) d[i] = s[i];
    } else if (d > s) {
        for (size_t i = n; i > 0; --i) d[i - 1] = s[i - 1];
    }
    return dst;
}

extern "C" int memcmp(const void* a, const void* b, size_t n) {
    const auto* pa = static_cast<const uint8_t*>(a);
    const auto* pb = static_cast<const uint8_t*>(b);
    for (size_t i = 0; i < n; ++i) {
        if (pa[i] != pb[i]) {
            return (pa[i] < pb[i]) ? -1 : 1;
        }
    }
    return 0;
}
