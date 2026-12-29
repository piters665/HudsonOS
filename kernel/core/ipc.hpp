#pragma once

#include "types.hpp"

namespace hudson::ipc {

// Fast synchronous IPC server callback.
// Executes in the direct fast-path rendezvous with zero dynamic allocation.
using HandlerFn = void (*)(const Message& request, Message& reply);

enum class Status : uint32_t {
    Ok              = 0,
    InvalidEndpoint = 1,
    QueueFull       = 2,
    QueueEmpty      = 3,
    NoHandler       = 4,
};

struct EndpointStats {
    uint64_t fast_calls;
    uint64_t async_sent;
    uint64_t async_recv;
};

struct BenchmarkResult {
    uint32_t iterations;
    uint64_t total_cycles;
    uint64_t cycles_per_call;
};

// Initialize all IPC endpoints and lock-free ring buffers.
void init();

// Register a server task and its direct fast-path handler on an endpoint.
Status register_endpoint(EndpointId ep, TaskId owner, HandlerFn handler, const char* name);

// Fast-path synchronous IPC call (client -> server -> reply).
// Single cache-line message handoff, O(1) endpoint dispatch, zero allocation.
Status call(EndpointId ep, TaskId sender, const Message& request, Message& reply);

// Convenience: send a string payload via fast-path IPC (uses OP_WRITE_STR if <=47B,
// otherwise OP_WRITE_PTR with zero-copy pointer passing).
Status call_write_str(EndpointId ep, TaskId sender, const char* str, uint32_t flags = 0, uint64_t extra = 0);

// Asynchronous lock-free SPSC ring-buffer IPC (power-of-two ring).
Status send_async(EndpointId ep, const Message& msg);
Status recv_async(EndpointId ep, Message& out_msg);

// Query statistics and metadata.
EndpointStats get_stats(EndpointId ep);
const char*   get_endpoint_name(EndpointId ep);

// Measure fast-path IPC round-trip latency using RDTSC against EP_BENCH.
BenchmarkResult benchmark(EndpointId bench_ep, uint32_t iterations = 10000);

} // namespace hudson::ipc
