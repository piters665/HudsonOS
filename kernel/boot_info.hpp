#pragma once

#include <cstddef>
#include <cstdint>

namespace hudson {

static constexpr uint32_t BOOT_INFO_MAGIC = 0x48554453u; // 'HUDS'

enum class BootMode : uint32_t {
    BIOS = 1,
    UEFI = 2,
};

struct FramebufferInfo {
    uint64_t address;     // Linear framebuffer physical base (0 if unavailable)
    uint32_t width;       // Pixels per row
    uint32_t height;      // Rows
    uint32_t pitch;       // Bytes per scanline
    uint8_t  bpp;         // Bits per pixel (expected 32)
    uint8_t  red_shift;   // Bit shift for red channel
    uint8_t  green_shift; // Bit shift for green channel
    uint8_t  blue_shift;  // Bit shift for blue channel
};

struct BootInfo {
    uint32_t        magic;         // Must equal BOOT_INFO_MAGIC
    BootMode        boot_mode;     // BIOS or UEFI
    uint32_t        reserved;
    uint32_t        pad;           // Explicit 8-byte alignment for vga_text_base
    uint64_t        vga_text_base; // 0xB8000 for BIOS VGA text mode, 0 otherwise
    FramebufferInfo framebuffer;   // GOP framebuffer info for UEFI
};

static_assert(sizeof(FramebufferInfo) == 24, "FramebufferInfo size must match bootloaders");
static_assert(sizeof(BootInfo) == 48, "BootInfo size must match bootloaders");
static_assert(offsetof(BootInfo, magic) == 0, "magic offset mismatch");
static_assert(offsetof(BootInfo, boot_mode) == 4, "boot_mode offset mismatch");
static_assert(offsetof(BootInfo, vga_text_base) == 16, "vga_text_base offset mismatch");
static_assert(offsetof(BootInfo, framebuffer) == 24, "framebuffer offset mismatch");

} // namespace hudson
