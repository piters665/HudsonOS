#include "ipc.hpp"

namespace hudson::ipc {

namespace {

constexpr uint32_t RING_CAPACITY = 16; // Must be power of 2
constexpr uint32_t RING_MASK     = RING_CAPACITY - 1;

static_assert((RING_CAPACITY & RING_MASK) == 0, "RING_CAPACITY must be a power of 2");

struct alignas(64) EndpointSlot {
    bool        active;
    TaskId      owner;
    HandlerFn   handler;
    const char* name;

    // Statistics
    uint64_t    fast_calls;
    uint64_t    async_sent;
    uint64_t    async_recv;

    // Lock-free SPSC ring buffer for asynchronous IPC
    alignas(64) volatile uint32_t head;
    alignas(64) volatile uint32_t tail;
    alignas(64) Message ring[RING_CAPACITY];
};

EndpointSlot g_endpoints[EP_MAX];

inline bool valid_ep(EndpointId ep) {
    return ep > EP_NONE && ep < EP_MAX;
}

inline void compiler_barrier() {
    asm volatile("" ::: "memory");
}

} // namespace

void init() {
    for (uint32_t i = 0; i < EP_MAX; ++i) {
        g_endpoints[i].active     = false;
        g_endpoints[i].owner      = INVALID_TASK;
        g_endpoints[i].handler    = nullptr;
        g_endpoints[i].name       = "";
        g_endpoints[i].fast_calls = 0;
        g_endpoints[i].async_sent = 0;
        g_endpoints[i].async_recv = 0;
        g_endpoints[i].head       = 0;
        g_endpoints[i].tail       = 0;
    }
}

Status register_endpoint(EndpointId ep, TaskId owner, HandlerFn handler, const char* name) {
    if (!valid_ep(ep) || handler == nullptr) {
        return Status::InvalidEndpoint;
    }
    EndpointSlot& slot = g_endpoints[ep];
    slot.owner   = owner;
    slot.handler = handler;
    slot.name    = (name != nullptr) ? name : "unnamed";
    slot.head    = 0;
    slot.tail    = 0;
    slot.active  = true;
    return Status::Ok;
}

Status call(EndpointId ep, TaskId sender, const Message& request, Message& reply) {
    if (!valid_ep(ep)) [[unlikely]] {
        return Status::InvalidEndpoint;
    }
    EndpointSlot& slot = g_endpoints[ep];
    if (!slot.active || slot.handler == nullptr) [[unlikely]] {
        return Status::NoHandler;
    }

    // Fast-path synchronous rendezvous: avoid copying into any ring buffer.
    // Stamp sender ID directly into a single cache-line register frame.
    Message frame = request;
    frame.sender  = sender;

    slot.handler(frame, reply);
    ++slot.fast_calls;
    return Status::Ok;
}

Status call_write_str(EndpointId ep, TaskId sender, const char* str, uint32_t flags, uint64_t extra) {
    Message req{};
    Message rep{};
    req.flags = flags;

    const uint32_t len = str_len(str);
    if (len < sizeof(req.args) && extra == 0) {
        // Inline short message directly inside the 64-byte IPC frame
        req.tag = OP_WRITE_STR;
        copy_str_to_msg(req, str);
    } else {
        // Zero-copy pointer passing for longer strings or extra display args
        req.tag     = OP_WRITE_PTR;
        req.length  = len;
        req.args[0] = reinterpret_cast<uint64_t>(str);
        req.args[1] = len;
        req.args[2] = extra;
    }

    return call(ep, sender, req, rep);
}

Status send_async(EndpointId ep, const Message& msg) {
    if (!valid_ep(ep)) [[unlikely]] {
        return Status::InvalidEndpoint;
    }
    EndpointSlot& slot = g_endpoints[ep];
    const uint32_t head = slot.head;
    const uint32_t tail = slot.tail;
    if ((head - tail) >= RING_CAPACITY) {
        return Status::QueueFull;
    }

    slot.ring[head & RING_MASK] = msg;
    compiler_barrier();
    slot.head = head + 1;
    ++slot.async_sent;
    return Status::Ok;
}

Status recv_async(EndpointId ep, Message& out_msg) {
    if (!valid_ep(ep)) [[unlikely]] {
        return Status::InvalidEndpoint;
    }
    EndpointSlot& slot = g_endpoints[ep];
    const uint32_t tail = slot.tail;
    const uint32_t head = slot.head;
    if (tail == head) {
        return Status::QueueEmpty;
    }

    out_msg = slot.ring[tail & RING_MASK];
    compiler_barrier();
    slot.tail = tail + 1;
    ++slot.async_recv;
    return Status::Ok;
}

EndpointStats get_stats(EndpointId ep) {
    if (!valid_ep(ep)) {
        return EndpointStats{};
    }
    const EndpointSlot& slot = g_endpoints[ep];
    return EndpointStats{slot.fast_calls, slot.async_sent, slot.async_recv};
}

const char* get_endpoint_name(EndpointId ep) {
    if (!valid_ep(ep)) {
        return "invalid";
    }
    return g_endpoints[ep].name;
}

BenchmarkResult benchmark(EndpointId bench_ep, uint32_t iterations) {
    BenchmarkResult res{iterations, 0, 0};
    if (iterations == 0 || !valid_ep(bench_ep)) {
        return res;
    }

    Message req{};
    Message rep{};
    req.tag     = OP_PING;
    req.length  = sizeof(uint64_t);
    req.args[0] = 0;

    // Warm-up call
    (void)call(bench_ep, TASK_INIT, req, rep);

    const uint64_t start = rdtsc();
    for (uint32_t i = 0; i < iterations; ++i) {
        req.args[0] = i;
        (void)call(bench_ep, TASK_INIT, req, rep);
    }
    const uint64_t end = rdtsc();

    res.total_cycles    = end - start;
    res.cycles_per_call = res.total_cycles / iterations;
    return res;
}

} // namespace hudson::ipc
