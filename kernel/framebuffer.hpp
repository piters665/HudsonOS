#pragma once

#include "boot_info.hpp"
#include <cstdint>

namespace hudson::fb {

void init(const FramebufferInfo& info);
bool is_available();
void clear(uint8_t r, uint8_t g, uint8_t b);
void draw_text(uint32_t x, uint32_t y, const char* str, uint8_t r, uint8_t g, uint8_t b, uint32_t scale = 2);

} // namespace hudson::fb
