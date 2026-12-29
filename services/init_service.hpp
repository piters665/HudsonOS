#pragma once

#include "../kernel/core/boot_detect.hpp"
#include "../kernel/core/ipc.hpp"

namespace hudson::services::init_srv {

// Runs the init/greeter task: communicates strictly via IPC to display
// "Hello World!", auto-detected firmware info, and fast-IPC benchmark results.
void run(const boot::DetectedFirmware& fw, const ipc::BenchmarkResult& bench);

} // namespace hudson::services::init_service
