#pragma once

#include "../kernel/core/types.hpp"

namespace hudson::services::serial_srv {

void init();
void handle_ipc(const Message& req, Message& rep);

} // namespace hudson::services::serial_srv
