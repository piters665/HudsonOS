#pragma once

#include "../kernel/core/boot_detect.hpp"
#include <cstdint>

namespace hudson::services::editor {

// Opens a full-screen nano-style text editor for the given VFS file node.
// Returns when the user presses Ctrl+X.
void open(uint32_t file_node_id, const boot::DetectedFirmware& fw);

} // namespace hudson::services::editor
