#include <stddef.h>
#include <stdint.h>

// Minimal freestanding libc & IEEE-754 double math helpers for MicroPython on HudsonOS.
// No host libc or libm is linked.

size_t strlen(const char* s) {
    size_t n = 0;
    while (s[n] != '\0') {
        ++n;
    }
    return n;
}

int strcmp(const char* a, const char* b) {
    while (*a != '\0' && *a == *b) {
        ++a;
        ++b;
    }
    return (int)(unsigned char)(*a) - (int)(unsigned char)(*b);
}

int strncmp(const char* a, const char* b, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (a[i] != b[i] || a[i] == '\0') {
            return (int)(unsigned char)a[i] - (int)(unsigned char)b[i];
        }
    }
    return 0;
}

char* strchr(const char* s, int c) {
    while (*s != '\0') {
        if (*s == (char)c) return (char*)s;
        ++s;
    }
    return (c == 0) ? (char*)s : NULL;
}

char* strrchr(const char* s, int c) {
    const char* last = NULL;
    while (*s != '\0') {
        if (*s == (char)c) last = s;
        ++s;
    }
    return (c == 0) ? (char*)s : (char*)last;
}

char* strncpy(char* dst, const char* src, size_t n) {
    size_t i = 0;
    for (; i < n && src[i] != '\0'; ++i) dst[i] = src[i];
    for (; i < n; ++i) dst[i] = '\0';
    return dst;
}

char* strcpy(char* dst, const char* src) {
    char* d = dst;
    while ((*d++ = *src++) != '\0') {}
    return dst;
}

char* strstr(const char* haystack, const char* needle) {
    if (*needle == '\0') return (char*)haystack;
    for (; *haystack != '\0'; ++haystack) {
        const char* h = haystack;
        const char* n = needle;
        while (*h != '\0' && *n != '\0' && *h == *n) { ++h; ++n; }
        if (*n == '\0') return (char*)haystack;
    }
    return NULL;
}

void abort(void) {
    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}

void __assert_fail(const char* expr, const char* file, unsigned int line, const char* func) {
    (void)expr; (void)file; (void)line; (void)func;
    abort();
}

// ============================================================================
// Minimal IEEE-754 double math (zero libm dependency)
// ============================================================================
static inline uint64_t dbl_bits(double x) {
    union { double d; uint64_t u; } v;
    v.d = x;
    return v.u;
}

static inline double bits_dbl(uint64_t u) {
    union { double d; uint64_t u; } v;
    v.u = u;
    return v.d;
}

int __isnan(double x) {
    uint64_t u = dbl_bits(x);
    return ((u & 0x7FF0000000000000ULL) == 0x7FF0000000000000ULL) && ((u & 0x000FFFFFFFFFFFFFULL) != 0);
}

int __isinf(double x) {
    uint64_t u = dbl_bits(x);
    return (u & 0x7FFFFFFFFFFFFFFFULL) == 0x7FF0000000000000ULL;
}

int isnan(double x) { return __isnan(x); }
int isinf(double x) { return __isinf(x); }
int isfinite(double x) { return (dbl_bits(x) & 0x7FF0000000000000ULL) != 0x7FF0000000000000ULL; }

double fabs(double x) {
    return bits_dbl(dbl_bits(x) & 0x7FFFFFFFFFFFFFFFULL);
}

double copysign(double x, double y) {
    return bits_dbl((dbl_bits(x) & 0x7FFFFFFFFFFFFFFFULL) | (dbl_bits(y) & 0x8000000000000000ULL));
}

double trunc(double x) {
    if (!isfinite(x)) return x;
    if (fabs(x) >= 4503599627370496.0) return x; // 2^52
    return (double)(int64_t)x;
}

double floor(double x) {
    double t = trunc(x);
    return (x < t) ? (t - 1.0) : t;
}

double ceil(double x) {
    double t = trunc(x);
    return (x > t) ? (t + 1.0) : t;
}

double rint(double x) {
    if (!isfinite(x)) return x;
    double f = floor(x);
    double diff = x - f;
    if (diff > 0.5) return f + 1.0;
    if (diff < 0.5) return f;
    int64_t fi = (int64_t)f;
    return (fi & 1LL) ? (f + 1.0) : f;
}

double nearbyint(double x) { return rint(x); }

double round(double x) {
    if (!isfinite(x)) return x;
    return (x >= 0.0) ? floor(x + 0.5) : ceil(x - 0.5);
}

double fmod(double x, double y) {
    if (y == 0.0 || !isfinite(x)) return bits_dbl(0x7FF8000000000000ULL);
    if (!isfinite(y)) return x;
    return x - trunc(x / y) * y;
}

double modf(double x, double* iptr) {
    double t = trunc(x);
    if (iptr) *iptr = t;
    return x - t;
}

double frexp(double x, int* exp) {
    uint64_t u = dbl_bits(x);
    int e = (int)((u >> 52) & 0x7FFu);
    if (e == 0) {
        if ((u & 0x7FFFFFFFFFFFFFFFULL) == 0) {
            if (exp) *exp = 0;
            return x;
        }
        // subnormal: scale up by 2^54
        u = dbl_bits(x * 18014398509481984.0);
        e = (int)((u >> 52) & 0x7FFu) - 54;
    } else if (e == 0x7FF) {
        if (exp) *exp = 0;
        return x;
    }
    if (exp) *exp = e - 1022;
    u = (u & 0x800FFFFFFFFFFFFFULL) | (1022ULL << 52);
    return bits_dbl(u);
}

double ldexp(double x, int exp) {
    if (!isfinite(x) || x == 0.0) return x;
    while (exp > 0) {
        int step = (exp > 100) ? 100 : exp;
        x *= bits_dbl((uint64_t)(1023 + step) << 52);
        exp -= step;
    }
    while (exp < 0) {
        int step = (exp < -100) ? -100 : exp;
        x *= bits_dbl((uint64_t)(1023 + step) << 52);
        exp -= step;
    }
    return x;
}

double sqrt(double x) {
    if (x < 0.0) return bits_dbl(0x7FF8000000000000ULL);
    if (x == 0.0 || !isfinite(x)) return x;
    double g = x;
    for (int i = 0; i < 40; ++i) {
        g = 0.5 * (g + x / g);
    }
    return g;
}

// Natural log / exp approximation for general float pow(x, y)
static double my_exp(double x) {
    if (x > 709.0) return bits_dbl(0x7FF0000000000000ULL);
    if (x < -709.0) return 0.0;
    // Range reduction: x = k * ln(2) + r
    double k_d = round(x * 1.4426950408889634);
    double r = x - k_d * 0.6931471805599453;
    double term = 1.0, sum = 1.0;
    for (int i = 1; i <= 18; ++i) {
        term *= r / (double)i;
        sum += term;
    }
    return ldexp(sum, (int)k_d);
}

static double my_ln(double x) {
    if (x <= 0.0) return bits_dbl(0xFFF0000000000000ULL);
    int e = 0;
    double m = frexp(x, &e); // [0.5, 1)
    double t = (m - 1.0) / (m + 1.0);
    double t2 = t * t;
    double sum = 0.0, term = t;
    for (int i = 1; i <= 25; i += 2) {
        sum += term / (double)i;
        term *= t2;
    }
    return 2.0 * sum + (double)e * 0.6931471805599453;
}

double pow(double x, double y) {
    if (y == 0.0) return 1.0;
    if (x == 1.0) return 1.0;
    if (x == 0.0) return (y > 0.0) ? 0.0 : bits_dbl(0x7FF0000000000000ULL);
    // Fast exact path for small integer exponents
    double yi = trunc(y);
    if (yi == y && fabs(yi) <= 1024.0) {
        int64_t n = (int64_t)yi;
        int neg = (n < 0);
        if (neg) n = -n;
        double res = 1.0, base = x;
        while (n > 0) {
            if (n & 1LL) res *= base;
            base *= base;
            n >>= 1;
        }
        return neg ? (1.0 / res) : res;
    }
    if (x < 0.0) return bits_dbl(0x7FF8000000000000ULL);
    return my_exp(y * my_ln(x));
}

double log(double x) { return my_ln(x); }
double exp(double x) { return my_exp(x); }
double log10(double x) { return my_ln(x) * 0.4342944819032518; }
double log2(double x) { return my_ln(x) * 1.4426950408889634; }
double nan(const char* tagp) { (void)tagp; return bits_dbl(0x7FF8000000000000ULL); }
