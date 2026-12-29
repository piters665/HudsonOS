#pragma once

#include <cstdint>

namespace hudson::vfs {

static constexpr uint32_t MAX_NODES      = 64;
static constexpr uint32_t MAX_NAME_LEN   = 32;
static constexpr uint32_t MAX_FILE_SIZE  = 4096;
static constexpr uint32_t INVALID_NODE   = 0xFFFFFFFFu;

enum class NodeType : uint8_t {
    Free = 0,
    Dir  = 1,
    File = 2,
};

struct Node {
    NodeType type;
    uint32_t parent;
    char     name[MAX_NAME_LEN];
    uint32_t size;
    char     data[MAX_FILE_SIZE];
};

void init();

// Path resolution (supports absolute '/...' and relative paths from cwd)
uint32_t resolve(const char* path, uint32_t cwd);
uint32_t get_root();
uint32_t get_cwd();
bool     set_cwd(const char* path);
void     get_abs_path(uint32_t node_id, char* out, uint32_t out_size);

// Node inspection & manipulation
const Node* get_node(uint32_t node_id);
uint32_t    create_dir(const char* path, uint32_t cwd);
uint32_t    create_file(const char* path, uint32_t cwd);
bool        write_file(uint32_t node_id, const char* content, uint32_t len);
bool        remove_node(const char* path, uint32_t cwd);

// Iteration over direct children of dir_id
uint32_t next_child(uint32_t dir_id, uint32_t prev_index);

} // namespace hudson::vfs
