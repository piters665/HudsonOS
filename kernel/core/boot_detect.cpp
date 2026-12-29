#include "boot_detect.hpp"

namespace hudson::boot {

DetectedFirmware detect_firmware(const BootInfo* info) {
    DetectedFirmware out{};
    out.boot_info_valid = (info != nullptr && info->magic == BOOT_INFO_MAGIC);

    if (out.boot_info_valid) {
        out.has_gop = (info->framebuffer.address != 0 &&
                       info->framebuffer.width > 0 &&
                       info->framebuffer.height > 0 &&
                       info->framebuffer.bpp == 32);
        out.has_vga = (info->vga_text_base != 0);

        if (info->boot_mode == BootMode::UEFI || out.has_gop) {
            out.mode    = BootMode::UEFI;
            out.is_uefi = true;
            out.name    = "UEFI";
            out.reason  = out.has_gop
                              ? "BootInfo(UEFI) + GOP framebuffer verified"
                              : "BootInfo(UEFI) verified";
            out.display = out.has_gop ? "GOP Framebuffer" : "Serial only";
            return out;
        }

        if (info->boot_mode == BootMode::BIOS || out.has_vga) {
            out.mode    = BootMode::BIOS;
            out.is_uefi = false;
            out.name    = "BIOS";
            out.reason  = "BootInfo(BIOS) + VGA text (0xB8000) verified";
            out.display = "VGA Text (0xB8000)";
            return out;
        }
    }

    // Fallback: assume Legacy BIOS VGA text mode if BootInfo was missing
    out.mode    = BootMode::BIOS;
    out.is_uefi = false;
    out.has_gop = false;
    out.has_vga = true;
    out.name    = "BIOS";
    out.reason  = "Fallback (no valid BootInfo -> VGA 0xB8000)";
    out.display = "VGA Text (0xB8000)";
    return out;
}

} // namespace hudson::boot
