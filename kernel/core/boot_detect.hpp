#pragma once

#include "../boot_info.hpp"

namespace hudson::boot {

struct DetectedFirmware {
    BootMode    mode;
    bool        is_uefi;
    bool        has_gop;
    bool        has_vga;
    bool        boot_info_valid;
    const char* name;    // "UEFI" or "BIOS"
    const char* reason;  // Short explanation of how firmware was detected
    const char* display; // "GOP Framebuffer" or "VGA Text (0xB8000)"
};

// Automatically detects whether HudsonOS was booted via BIOS or UEFI.
// Validates BootInfo magic first, then cross-checks display hardware descriptors.
DetectedFirmware detect_firmware(const BootInfo* info);

} // namespace hudson::boot
