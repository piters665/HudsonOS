#include "serial_server.hpp"
#include "../kernel/serial.hpp"

namespace hudson::services::serial_srv {

void init() {
    serial::init();
}

void handle_ipc(const Message& req, Message& rep) {
    rep.sender = TASK_SERIAL;
    rep.length = 0;

    switch (req.tag) {
        case OP_INIT:
            serial::init();
            rep.tag = OP_OK;
            break;

        case OP_WRITE_STR: {
            const char* str = reinterpret_cast<const char*>(req.args);
            serial::write(str);
            rep.tag = OP_OK;
            break;
        }

        case OP_WRITE_PTR: {
            const char* str = reinterpret_cast<const char*>(req.args[0]);
            if (str != nullptr) {
                serial::write(str);
                rep.tag = OP_OK;
            } else {
                rep.tag = OP_ERR;
            }
            break;
        }

        case OP_PUT_CHAR: {
            const char ch = static_cast<char>(req.args[0] & 0xFFu);
            if (ch == '\b') {
                serial::write("\b \b");
            } else {
                serial::write_char(ch);
            }
            rep.tag = OP_OK;
            break;
        }

        default:
            rep.tag = OP_ERR;
            break;
    }
}

} // namespace hudson::services::serial_srv
