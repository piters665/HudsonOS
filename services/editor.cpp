#include "editor.hpp"
#include "../kernel/core/ipc.hpp"
#include "../kernel/core/types.hpp"
#include "../kernel/framebuffer.hpp"
#include "../kernel/keyboard.hpp"
#include "../kernel/vga.hpp"
#include "../kernel/vfs.hpp"
#include "gop_server.hpp"
#include "vga_server.hpp"

namespace hudson::services::editor {

namespace {

constexpr uint32_t MAX_LINES = 64;
constexpr uint32_t MAX_COLS  = 78;
constexpr uint32_t VIEW_ROWS = 21;

struct EditorState {
    char     lines[MAX_LINES][MAX_COLS + 1];
    uint32_t num_lines;
    uint32_t cur_row;
    uint32_t cur_col;
    uint32_t scroll_top;
    bool     modified;
    char     status_msg[48];
};

EditorState g_ed;

uint32_t line_len(uint32_t r) {
    uint32_t n = 0;
    while (n < MAX_COLS && g_ed.lines[r][n] != '\0') ++n;
    return n;
}

void set_status(const char* s) {
    uint32_t i = 0;
    while (i + 1 < sizeof(g_ed.status_msg) && s[i] != '\0') {
        g_ed.status_msg[i] = s[i];
        ++i;
    }
    g_ed.status_msg[i] = '\0';
}

void load_from_node(const vfs::Node* node) {
    for (uint32_t r = 0; r < MAX_LINES; ++r) g_ed.lines[r][0] = '\0';
    g_ed.num_lines  = 1;
    g_ed.cur_row    = 0;
    g_ed.cur_col    = 0;
    g_ed.scroll_top = 0;
    g_ed.modified   = false;
    set_status("Ready");

    if (node == nullptr || node->size == 0) return;

    uint32_t r = 0;
    uint32_t c = 0;
    for (uint32_t i = 0; i < node->size && r < MAX_LINES; ++i) {
        const char ch = node->data[i];
        if (ch == '\r') continue;
        if (ch == '\n') {
            g_ed.lines[r][c] = '\0';
            if (r + 1 < MAX_LINES) {
                ++r;
                c = 0;
            }
            continue;
        }
        if (c < MAX_COLS) {
            g_ed.lines[r][c++] = ch;
        }
    }
    g_ed.lines[r][c] = '\0';
    g_ed.num_lines   = r + 1;
}

void save_to_node(uint32_t node_id) {
    static char flat[vfs::MAX_FILE_SIZE];
    uint32_t pos = 0;
    for (uint32_t r = 0; r < g_ed.num_lines && pos + 2 < sizeof(flat); ++r) {
        const uint32_t len = line_len(r);
        for (uint32_t c = 0; c < len && pos + 2 < sizeof(flat); ++c) {
            flat[pos++] = g_ed.lines[r][c];
        }
        if (r + 1 < g_ed.num_lines && pos + 2 < sizeof(flat)) {
            flat[pos++] = '\n';
        }
    }
    flat[pos] = '\0';
    if (vfs::write_file(node_id, flat, pos)) {
        g_ed.modified = false;
        set_status("Saved");
    } else {
        set_status("Save failed");
    }
}

void render_vga(const char* abs_path) {
    vga::clear(vga::Color::LightGray, vga::Color::Black);

    // Top bar (row 0)
    char bar[81];
    for (int i = 0; i < 80; ++i) bar[i] = ' ';
    bar[80] = '\0';
    const char* title = " HudsonOS nano | ";
    int pos = 0;
    for (int i = 0; title[i] != '\0' && pos < 80; ++i) bar[pos++] = title[i];
    for (int i = 0; abs_path[i] != '\0' && pos < 60; ++i) bar[pos++] = abs_path[i];
    const char* st = g_ed.modified ? " [Modified]" : " [Saved]";
    if (g_ed.status_msg[0] == 'R' && !g_ed.modified) st = "";
    for (int i = 0; st[i] != '\0' && pos < 80; ++i) bar[pos++] = st[i];
    vga::write_at(0, 0, bar, vga::Color::Black, vga::Color::LightGray);

    // Content rows (1 .. VIEW_ROWS)
    for (uint32_t vr = 0; vr < VIEW_ROWS; ++vr) {
        const uint32_t r = g_ed.scroll_top + vr;
        if (r >= g_ed.num_lines) break;
        vga::write_at(0, 1 + vr, g_ed.lines[r], vga::Color::White, vga::Color::Black);
    }

    // Cursor cell highlight
    if (g_ed.cur_row >= g_ed.scroll_top && g_ed.cur_row < g_ed.scroll_top + VIEW_ROWS) {
        const uint32_t vr  = g_ed.cur_row - g_ed.scroll_top;
        const uint32_t len = line_len(g_ed.cur_row);
        char ch[2] = {(g_ed.cur_col < len) ? g_ed.lines[g_ed.cur_row][g_ed.cur_col] : ' ', '\0'};
        vga::write_at(g_ed.cur_col, 1 + vr, ch, vga::Color::Black, vga::Color::Yellow);
    }

    // Bottom shortcut bar (rows 23-24)
    vga::write_at(0, 23, g_ed.status_msg, vga::Color::LightCyan, vga::Color::Black);
    vga::write_at(0, 24, "^S Save   ^X Exit   Arrows Move   Enter Newline   Bksp Delete",
                  vga::Color::Black, vga::Color::LightGray);
}

void render_gop(const char* abs_path) {
    fb::clear(0x10, 0x16, 0x22);

    // Top bar
    fb::fill_rect(0, 0, fb::width(), 28, 0x28, 0x38, 0x52);
    fb::draw_text(16, 6, "HudsonOS nano |", 0xFF, 0xFF, 0xFF, 2);
    fb::draw_text(280, 6, abs_path, 0x80, 0xE0, 0xFF, 2);
    if (g_ed.modified) {
        fb::draw_text(fb::width() - 180, 6, "[Modified]", 0xFF, 0xD0, 0x60, 2);
    }

    // Content rows
    constexpr uint32_t TOP_Y  = 40;
    constexpr uint32_t ROW_H  = 20;
    constexpr uint32_t COL_W  = 18;
    constexpr uint32_t LEFT_X = 16;

    for (uint32_t vr = 0; vr < VIEW_ROWS; ++vr) {
        const uint32_t r = g_ed.scroll_top + vr;
        if (r >= g_ed.num_lines) break;
        fb::draw_text(LEFT_X, TOP_Y + vr * ROW_H, g_ed.lines[r], 0xE8, 0xEE, 0xF8, 2);
    }

    // Cursor block
    if (g_ed.cur_row >= g_ed.scroll_top && g_ed.cur_row < g_ed.scroll_top + VIEW_ROWS) {
        const uint32_t vr = g_ed.cur_row - g_ed.scroll_top;
        const uint32_t cx = LEFT_X + g_ed.cur_col * COL_W;
        const uint32_t cy = TOP_Y + vr * ROW_H;
        fb::fill_rect(cx, cy + 14, 16, 3, 0x60, 0xE0, 0xFF);
    }

    // Bottom shortcut bar
    const uint32_t bot_y = fb::height() - 32;
    fb::fill_rect(0, bot_y, fb::width(), 32, 0x28, 0x38, 0x52);
    fb::draw_text(16, bot_y + 8, "^S Save   ^X Exit   Arrows Move   Enter Newline", 0xFF, 0xFF, 0xFF, 2);
    fb::draw_text(fb::width() - 220, bot_y + 8, g_ed.status_msg, 0x90, 0xF0, 0x90, 2);
}

void render(const boot::DetectedFirmware& fw, const char* abs_path) {
    if (fw.is_uefi && fw.has_gop) {
        render_gop(abs_path);
    } else {
        render_vga(abs_path);
    }
}

void insert_char(char ch) {
    const uint32_t len = line_len(g_ed.cur_row);
    if (len >= MAX_COLS) return;
    for (uint32_t i = len + 1; i > g_ed.cur_col; --i) {
        g_ed.lines[g_ed.cur_row][i] = g_ed.lines[g_ed.cur_row][i - 1];
    }
    g_ed.lines[g_ed.cur_row][g_ed.cur_col] = ch;
    ++g_ed.cur_col;
    g_ed.modified = true;
}

void insert_newline() {
    if (g_ed.num_lines >= MAX_LINES) return;
    for (uint32_t r = g_ed.num_lines; r > g_ed.cur_row + 1; --r) {
        for (uint32_t c = 0; c <= MAX_COLS; ++c) {
            g_ed.lines[r][c] = g_ed.lines[r - 1][c];
        }
    }
    ++g_ed.num_lines;

    // Move tail of current line to new line
    const uint32_t len = line_len(g_ed.cur_row);
    uint32_t nc = 0;
    for (uint32_t c = g_ed.cur_col; c <= len; ++c) {
        g_ed.lines[g_ed.cur_row + 1][nc++] = g_ed.lines[g_ed.cur_row][c];
    }
    g_ed.lines[g_ed.cur_row][g_ed.cur_col] = '\0';

    ++g_ed.cur_row;
    g_ed.cur_col  = 0;
    g_ed.modified = true;
}

void handle_backspace() {
    if (g_ed.cur_col > 0) {
        const uint32_t len = line_len(g_ed.cur_row);
        for (uint32_t c = g_ed.cur_col - 1; c < len; ++c) {
            g_ed.lines[g_ed.cur_row][c] = g_ed.lines[g_ed.cur_row][c + 1];
        }
        --g_ed.cur_col;
        g_ed.modified = true;
    } else if (g_ed.cur_row > 0) {
        const uint32_t prev_len = line_len(g_ed.cur_row - 1);
        const uint32_t cur_len  = line_len(g_ed.cur_row);
        uint32_t c = 0;
        while (c < cur_len && prev_len + c < MAX_COLS) {
            g_ed.lines[g_ed.cur_row - 1][prev_len + c] = g_ed.lines[g_ed.cur_row][c];
            ++c;
        }
        g_ed.lines[g_ed.cur_row - 1][prev_len + c] = '\0';

        for (uint32_t r = g_ed.cur_row; r + 1 < g_ed.num_lines; ++r) {
            for (uint32_t k = 0; k <= MAX_COLS; ++k) {
                g_ed.lines[r][k] = g_ed.lines[r + 1][k];
            }
        }
        --g_ed.num_lines;
        --g_ed.cur_row;
        g_ed.cur_col  = prev_len;
        g_ed.modified = true;
    }
}

void clamp_scroll() {
    if (g_ed.cur_row < g_ed.scroll_top) {
        g_ed.scroll_top = g_ed.cur_row;
    } else if (g_ed.cur_row >= g_ed.scroll_top + VIEW_ROWS) {
        g_ed.scroll_top = g_ed.cur_row - VIEW_ROWS + 1;
    }
    const uint32_t len = line_len(g_ed.cur_row);
    if (g_ed.cur_col > len) g_ed.cur_col = len;
}

} // namespace

void open(uint32_t file_node_id, const boot::DetectedFirmware& fw) {
    const vfs::Node* node = vfs::get_node(file_node_id);
    if (node == nullptr || node->type != vfs::NodeType::File) return;

    char abs_path[128];
    vfs::get_abs_path(file_node_id, abs_path, sizeof(abs_path));

    load_from_node(node);
    render(fw, abs_path);

    Message poll_req{};
    Message poll_rep{};
    poll_req.tag = OP_POLL_CHAR;

    for (;;) {
        if (ipc::call(EP_KEYBOARD, TASK_INIT, poll_req, poll_rep) == ipc::Status::Ok &&
            poll_rep.tag == OP_CHAR) {
            const int key = static_cast<int>(poll_rep.args[0]);

            if (key == keyboard::KEY_CTRL_X) {
                break;
            }
            if (key == keyboard::KEY_CTRL_S) {
                save_to_node(file_node_id);
            } else if (key == keyboard::KEY_UP) {
                if (g_ed.cur_row > 0) --g_ed.cur_row;
            } else if (key == keyboard::KEY_DOWN) {
                if (g_ed.cur_row + 1 < g_ed.num_lines) ++g_ed.cur_row;
            } else if (key == keyboard::KEY_LEFT) {
                if (g_ed.cur_col > 0) --g_ed.cur_col;
            } else if (key == keyboard::KEY_RIGHT) {
                if (g_ed.cur_col < line_len(g_ed.cur_row)) ++g_ed.cur_col;
            } else if (key == '\n') {
                insert_newline();
            } else if (key == '\b') {
                handle_backspace();
            } else if (key >= ' ' && key <= '~') {
                insert_char(static_cast<char>(key));
            }

            clamp_scroll();
            render(fw, abs_path);
        } else {
            asm volatile("pause");
        }
    }
}

} // namespace hudson::services::editor
