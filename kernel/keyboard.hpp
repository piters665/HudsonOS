#pragma once

#include <cstdint>

namespace hudson::keyboard {

enum KeyCode : int {
    KEY_NONE  = 0,
    KEY_CTRL_S = 0x13,
    KEY_CTRL_X = 0x18,
    KEY_UP    = 0x100,
    KEY_DOWN  = 0x101,
    KEY_LEFT  = 0x102,
    KEY_RIGHT = 0x103,
};

enum class InputSource : uint8_t {
    None   = 0,
    PS2    = 1,
    USB    = 2,
    Serial = 3,
};

void        init();
bool        poll_key(int& out_key);
InputSource last_source();
const char* source_name(InputSource src);

} // namespace hudson::keyboard
