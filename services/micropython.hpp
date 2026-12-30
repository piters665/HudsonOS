#pragma once

#include <cstdint>

namespace hudson::services::micropython {

// Executes a Python source buffer from the VFS.
// Supports `print`, `input`, `len`, `str`, `int`, `range`, `if/elif/else`,
// `while`, `for`, `def/return`, lists, strings, integers, and booleans.
bool run_source(const char* source, uint32_t length);

} // namespace hudson::services::micropython
