#pragma once

#include "../boot_info.hpp"

namespace hudson::microkernel {

// Minimal microkernel entry point:
//   1. Auto-detects BIOS vs UEFI firmware
//   2. Initializes fast IPC subsystem
//   3. Registers isolated service servers (serial, display, bench)
//   4. Runs fast-IPC RDTSC benchmark
//   5. Launches init_service (all output flows through IPC)
[[noreturn]] void start(const BootInfo* info);

} // namespace hudson::microkernel
