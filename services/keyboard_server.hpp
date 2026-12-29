#pragma once

#include "../kernel/core/types.hpp"

namespace hudson::services::keyboard_srv {

void init();
void handle_ipc(const Message& req, Message& rep);

} // namespace hudson::services::keyboard_srv
