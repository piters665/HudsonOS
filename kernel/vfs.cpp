#include "vfs.hpp"

namespace hudson::vfs {

namespace {

Node     g_nodes[MAX_NODES];
uint32_t g_root_id = 0;
uint32_t g_cwd_id  = 0;

bool eq_str(const char* a, const char* b) {
    uint32_t i = 0;
    while (a[i] != '\0' && b[i] != '\0') {
        if (a[i] != b[i]) {
            return false;
        }
        ++i;
    }
    return a[i] == b[i];
}

// Case-insensitive match specifically for top-level /core vs /Core convenience
bool eq_component(const char* a, const char* b) {
    if (eq_str(a, b)) {
        return true;
    }
    auto lower = [](char c) -> char {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    };
    if ((eq_str(a, "core") || eq_str(a, "Core")) && (eq_str(b, "core") || eq_str(b, "Core"))) {
        return lower(a[0]) == lower(b[0]);
    }
    return false;
}

void copy_str(char* dst, const char* src, uint32_t max_len) {
    uint32_t i = 0;
    while (i + 1 < max_len && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

uint32_t alloc_node(NodeType type, uint32_t parent, const char* name) {
    for (uint32_t i = 0; i < MAX_NODES; ++i) {
        if (g_nodes[i].type == NodeType::Free) {
            g_nodes[i].type   = type;
            g_nodes[i].parent = parent;
            g_nodes[i].size   = 0;
            g_nodes[i].data[0] = '\0';
            copy_str(g_nodes[i].name, name, MAX_NAME_LEN);
            return i;
        }
    }
    return INVALID_NODE;
}

uint32_t find_child(uint32_t dir_id, const char* name) {
    if (dir_id >= MAX_NODES || g_nodes[dir_id].type != NodeType::Dir) {
        return INVALID_NODE;
    }
    if (eq_str(name, ".")) {
        return dir_id;
    }
    if (eq_str(name, "..")) {
        return g_nodes[dir_id].parent;
    }
    for (uint32_t i = 0; i < MAX_NODES; ++i) {
        if (g_nodes[i].type != NodeType::Free &&
            i != dir_id &&
            g_nodes[i].parent == dir_id &&
            eq_component(g_nodes[i].name, name)) {
            return i;
        }
    }
    return INVALID_NODE;
}

bool split_parent(const char* path, uint32_t cwd, uint32_t& out_parent, char* out_leaf) {
    if (path == nullptr || path[0] == '\0') {
        return false;
    }
    char buf[128];
    copy_str(buf, path, sizeof(buf));

    // Strip trailing slashes
    uint32_t len = 0;
    while (buf[len] != '\0') ++len;
    while (len > 1 && buf[len - 1] == '/') {
        buf[--len] = '\0';
    }

    // Find last '/'
    int last_slash = -1;
    for (uint32_t i = 0; i < len; ++i) {
        if (buf[i] == '/') {
            last_slash = static_cast<int>(i);
        }
    }

    if (last_slash < 0) {
        out_parent = cwd;
        copy_str(out_leaf, buf, MAX_NAME_LEN);
        return out_leaf[0] != '\0';
    }

    copy_str(out_leaf, buf + last_slash + 1, MAX_NAME_LEN);
    if (out_leaf[0] == '\0') {
        return false;
    }

    if (last_slash == 0) {
        out_parent = g_root_id;
        return true;
    }

    buf[last_slash] = '\0';
    out_parent = resolve(buf, cwd);
    return out_parent != INVALID_NODE;
}

void seed_file(uint32_t dir_id, const char* name, const char* text) {
    const uint32_t id = alloc_node(NodeType::File, dir_id, name);
    if (id != INVALID_NODE) {
        uint32_t len = 0;
        while (text[len] != '\0') ++len;
        write_file(id, text, len);
    }
}

} // namespace

void init() {
    for (uint32_t i = 0; i < MAX_NODES; ++i) {
        g_nodes[i].type   = NodeType::Free;
        g_nodes[i].parent = 0;
        g_nodes[i].size   = 0;
        g_nodes[i].name[0] = '\0';
    }

    // Root '/'
    g_root_id = alloc_node(NodeType::Dir, 0, "/");
    g_nodes[g_root_id].parent = g_root_id;

    // System space: /core
    const uint32_t core_dir = alloc_node(NodeType::Dir, g_root_id, "core");
    seed_file(
        core_dir,
        "hrc.conf",
        "# HudsonOS Service Configuration (hrc)\n"
        "serial_srv = 0\n"
        "display_srv = 1\n"
        "keyboard_srv = 2\n"
        "usb_srv = 3\n"
        "vfs_srv = 4\n"
        "shell_srv = 5\n"
    );
    seed_file(
        core_dir,
        "sys.inf",
        "HudsonOS x86_64 Microkernel\n"
        "Kernel: /core/kernel.bin\n"
        "Init: hrc (/core/hrc.conf)\n"
    );

    // User space: /usr
    const uint32_t usr_dir = alloc_node(NodeType::Dir, g_root_id, "usr");
    seed_file(
        usr_dir,
        "readme.txt",
        "Welcome to HudsonOS user space (/usr).\n"
        "Use 'help' to list commands or 'nano readme.txt' to edit.\n"
    );

    g_cwd_id = usr_dir;
}

uint32_t get_root() { return g_root_id; }
uint32_t get_cwd()  { return g_cwd_id; }

uint32_t resolve(const char* path, uint32_t cwd) {
    if (path == nullptr || path[0] == '\0') {
        return cwd;
    }

    uint32_t cur = (path[0] == '/') ? g_root_id : cwd;
    uint32_t i   = (path[0] == '/') ? 1 : 0;

    while (path[i] != '\0') {
        while (path[i] == '/') ++i;
        if (path[i] == '\0') break;

        char comp[MAX_NAME_LEN];
        uint32_t c = 0;
        while (path[i] != '\0' && path[i] != '/' && c + 1 < MAX_NAME_LEN) {
            comp[c++] = path[i++];
        }
        while (path[i] != '\0' && path[i] != '/') ++i;
        comp[c] = '\0';

        cur = find_child(cur, comp);
        if (cur == INVALID_NODE) {
            return INVALID_NODE;
        }
    }
    return cur;
}

bool set_cwd(const char* path) {
    const uint32_t target = resolve(path, g_cwd_id);
    if (target == INVALID_NODE || g_nodes[target].type != NodeType::Dir) {
        return false;
    }
    g_cwd_id = target;
    return true;
}

void get_abs_path(uint32_t node_id, char* out, uint32_t out_size) {
    if (node_id >= MAX_NODES || g_nodes[node_id].type == NodeType::Free) {
        copy_str(out, "/", out_size);
        return;
    }
    if (node_id == g_root_id) {
        copy_str(out, "/", out_size);
        return;
    }

    uint32_t stack[16];
    uint32_t depth = 0;
    uint32_t cur = node_id;
    while (cur != g_root_id && depth < 16) {
        stack[depth++] = cur;
        cur = g_nodes[cur].parent;
    }

    uint32_t pos = 0;
    while (depth > 0 && pos + 2 < out_size) {
        out[pos++] = '/';
        const char* name = g_nodes[stack[--depth]].name;
        for (uint32_t i = 0; name[i] != '\0' && pos + 1 < out_size; ++i) {
            out[pos++] = name[i];
        }
    }
    out[pos] = '\0';
}

const Node* get_node(uint32_t node_id) {
    if (node_id >= MAX_NODES || g_nodes[node_id].type == NodeType::Free) {
        return nullptr;
    }
    return &g_nodes[node_id];
}

uint32_t create_dir(const char* path, uint32_t cwd) {
    uint32_t parent = INVALID_NODE;
    char leaf[MAX_NAME_LEN];
    if (!split_parent(path, cwd, parent, leaf)) {
        return INVALID_NODE;
    }
    if (find_child(parent, leaf) != INVALID_NODE) {
        return INVALID_NODE;
    }
    return alloc_node(NodeType::Dir, parent, leaf);
}

uint32_t create_file(const char* path, uint32_t cwd) {
    uint32_t parent = INVALID_NODE;
    char leaf[MAX_NAME_LEN];
    if (!split_parent(path, cwd, parent, leaf)) {
        return INVALID_NODE;
    }
    const uint32_t existing = find_child(parent, leaf);
    if (existing != INVALID_NODE) {
        return (g_nodes[existing].type == NodeType::File) ? existing : INVALID_NODE;
    }
    return alloc_node(NodeType::File, parent, leaf);
}

bool write_file(uint32_t node_id, const char* content, uint32_t len) {
    if (node_id >= MAX_NODES || g_nodes[node_id].type != NodeType::File) {
        return false;
    }
    if (len >= MAX_FILE_SIZE) {
        len = MAX_FILE_SIZE - 1;
    }
    for (uint32_t i = 0; i < len; ++i) {
        g_nodes[node_id].data[i] = content[i];
    }
    g_nodes[node_id].data[len] = '\0';
    g_nodes[node_id].size      = len;
    return true;
}

bool remove_node(const char* path, uint32_t cwd) {
    const uint32_t target = resolve(path, cwd);
    if (target == INVALID_NODE || target == g_root_id || target == cwd) {
        return false;
    }
    if (g_nodes[target].type == NodeType::Dir) {
        // Require empty directory
        if (next_child(target, 0) != INVALID_NODE) {
            return false;
        }
    }
    g_nodes[target].type   = NodeType::Free;
    g_nodes[target].size   = 0;
    g_nodes[target].name[0] = '\0';
    return true;
}

uint32_t next_child(uint32_t dir_id, uint32_t prev_index) {
    for (uint32_t i = prev_index; i < MAX_NODES; ++i) {
        if (g_nodes[i].type != NodeType::Free && i != dir_id && g_nodes[i].parent == dir_id) {
            return i;
        }
    }
    return INVALID_NODE;
}

} // namespace hudson::vfs
