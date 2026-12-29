#include "keyboard_server.hpp"
#include "../kernel/keyboard.hpp"

namespace hudson::services::keyboard_srv {

void init() {
    keyboard::init();
}

void handle_ipc(const Message& req, Message& rep) {
    rep.sender = TASK_KEYBOARD;
    rep.length = 0;

    switch (req.tag) {
        case OP_INIT:
            keyboard::init();
            rep.tag = OP_OK;
            break;

        case OP_POLL_CHAR: {
            int key = 0;
            if (keyboard::poll_key(key)) {
                rep.tag     = OP_CHAR;
                rep.length  = sizeof(uint32_t);
                rep.args[0] = static_cast<uint64_t>(static_cast<uint32_t>(key));
            } else {
                rep.tag = OP_NO_CHAR;
            }
            break;
        }

        default:
            rep.tag = OP_ERR;
            break;
    }
}

} // namespace hudson::services::keyboard_srv
