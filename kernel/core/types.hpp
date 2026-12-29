#pragma once

#include <cstdint>

namespace hudson {

using TaskId     = uint32_t;
using EndpointId = uint32_t;

static constexpr TaskId INVALID_TASK         = 0;
static constexpr EndpointId INVALID_ENDPOINT = 0;

// Well-known microkernel IPC endpoints
enum WellKnownEndpoint : EndpointId {
    EP_NONE     = 0,
    EP_SERIAL   = 1,
    EP_DISPLAY  = 2,
    EP_BENCH    = 3,
    EP_KEYBOARD = 4,
    EP_MAX      = 16,
};

// Well-known microkernel service task IDs
enum WellKnownTask : TaskId {
    TASK_KERNEL   = 1,
    TASK_SERIAL   = 2,
    TASK_DISPLAY  = 3,
    TASK_BENCH    = 4,
    TASK_INIT     = 5,
    TASK_KEYBOARD = 6,
};

// IPC operation tags
enum IpcOp : uint32_t {
    OP_PING        = 0x0001,
    OP_PONG        = 0x0002,
    OP_INIT        = 0x0010,
    OP_CLEAR       = 0x0011,
    OP_WRITE_STR   = 0x0012, // inline short string (up to 47 bytes) in payload
    OP_WRITE_PTR   = 0x0013, // pointer in args[0], length in args[1]
    OP_PUT_CHAR    = 0x0014, // single char in args[0], optional style in args[1]
    OP_POLL_CHAR   = 0x0020, // request next typed character
    OP_CHAR        = 0x0021, // reply with character in args[0]
    OP_NO_CHAR     = 0x0022, // reply when no key is available
    OP_OK          = 0x0100,
    OP_ERR         = 0x01FF,
};

// Single x86_64 cache-line IPC message (exactly 64 bytes)
struct alignas(64) Message {
    TaskId   sender;      // 4 bytes (offset 0)
    uint32_t tag;         // 4 bytes (offset 4) — IpcOp
    uint32_t length;      // 4 bytes (offset 8) — valid payload bytes
    uint32_t flags;       // 4 bytes (offset 12) — reserved / x,y coords packed
    uint64_t args[6];     // 48 bytes (offset 16..63) — raw registers or 48B inline text
};

static_assert(sizeof(Message) == 64, "IPC Message must fit in a single 64-byte cache line");
static_assert(alignof(Message) == 64, "IPC Message must be 64-byte aligned");

// Utility: pack (col/x, row/y) into Message::flags or args
constexpr uint32_t pack_u16_pair(uint16_t a, uint16_t b) {
    return (static_cast<uint32_t>(a) << 16) | static_cast<uint32_t>(b);
}
constexpr uint16_t unpack_hi(uint32_t v) { return static_cast<uint16_t>(v >> 16); }
constexpr uint16_t unpack_lo(uint32_t v) { return static_cast<uint16_t>(v & 0xFFFFu); }

// Inline string copy helper (freestanding, no libc)
inline uint32_t copy_str_to_msg(Message& msg, const char* str) {
    auto* dst = reinterpret_cast<char*>(msg.args);
    uint32_t i = 0;
    while (i < sizeof(msg.args) - 1 && str[i] != '\0') {
        dst[i] = str[i];
        ++i;
    }
    dst[i] = '\0';
    msg.length = i;
    return i;
}

inline uint32_t str_len(const char* s) {
    uint32_t n = 0;
    while (s[n] != '\0') {
        ++n;
    }
    return n;
}

inline uint64_t rdtsc() {
    uint32_t lo, hi;
    asm volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (static_cast<uint64_t>(hi) << 32) | lo;
}

} // namespace hudson
