#pragma once

#include "../kernel/core/boot_detect.hpp"
#include "../kernel/core/ipc.hpp"

namespace hudson::services::shell {

// Runs the interactive HudsonOS shell over IPC endpoints.
[[noreturn]] void run(const boot::DetectedFirmware& fw, const ipc::BenchmarkResult& bench);

} // namespace hudson::services::shell
