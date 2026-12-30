#pragma once

#include "../kernel/core/boot_detect.hpp"
#include "../kernel/core/ipc.hpp"
#include <cstdint>

namespace hudson::services::micropython {

void set_context(const boot::DetectedFirmware& fw, const ipc::BenchmarkResult& bench);

// Runs the real upstream MicroPython VM on a VFS source buffer.
bool run_source(const char* source, uint32_t length);

} // namespace hudson::services::micropython
