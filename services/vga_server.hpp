#pragma once

#include "../kernel/core/types.hpp"

namespace hudson::services::vga_srv {

// Pack (fg, bg) into extra arg for VGA text rendering
constexpr uint64_t pack_vga_colors(uint8_t fg, uint8_t bg) {
    return (static_cast<uint64_t>(bg) << 8) | static_cast<uint64_t>(fg);
}

void init(uint64_t base_addr);
void handle_ipc(const Message& req, Message& rep);

} // namespace hudson::services::vga_srv
