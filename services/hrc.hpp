#pragma once

#include <cstdint>

namespace hudson::services::hrc {

static constexpr uint32_t MAX_HRC_SERVICES = 16;

struct ServiceEntry {
    char     name[32];
    uint32_t pid;
    bool     ok;
};

// Reads and validates /core/hrc.conf strictly.
// Prints "(pid N) <service> [OK]" or "(pid N) <service> [FAIL]" via IPC.
// Returns true ONLY if /core/hrc.conf exists, has >= 1 valid service,
// and contains no syntax errors, unknown service names, or invalid PIDs.
bool boot_and_verify();

uint32_t            service_count();
const ServiceEntry* get_service(uint32_t index);

} // namespace hudson::services::hrc
