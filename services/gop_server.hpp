#pragma once

#include "../kernel/boot_info.hpp"
#include "../kernel/core/types.hpp"

namespace hudson::services::gop_srv {

// Pack (r, g, b, scale) into a uint64_t for GOP text rendering IPC calls
constexpr uint64_t pack_gop_style(uint8_t r, uint8_t g, uint8_t b, uint8_t scale) {
    return (static_cast<uint64_t>(scale) << 24) |
           (static_cast<uint64_t>(r) << 16) |
           (static_cast<uint64_t>(g) << 8) |
           static_cast<uint64_t>(b);
}

void init(const FramebufferInfo& info);
void handle_ipc(const Message& req, Message& rep);

} // namespace hudson::services::gop_srv
