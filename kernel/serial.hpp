#pragma once

namespace hudson::serial {

void init();
void write_char(char c);
void write(const char* str);

} // namespace hudson::serial
