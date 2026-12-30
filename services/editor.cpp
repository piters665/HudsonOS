#include "editor.hpp"
#include "../kernel/core/ipc.hpp"
#include "../kernel/core/types.hpp"
#include "../kernel/framebuffer.hpp"
#include "../kernel/keyboard.hpp"
#include "../kernel/vga.hpp"
#include "../kernel/vfs.hpp"

namespace hudson::services::editor {

namespace {

constexpr uint32_t MAX_LINES = 128;
constexpr uint32_t MAX_COLS  = 256;
constexpr uint32_t VGA_COLS  = 80;
constexpr uint32_t VGA_ROWS  = 22; // rows 1..22

struct EditorState {
    char     lines[MAX_LINES][MAX_COLS + 1];
    uint32_t num_lines;
    uint32_t cur_row;
    uint32_t cur_col;
    uint32_t prev_row;
    uint32_t scroll_top;
    uint32_t scroll_left;
    uint32_t prev_scroll_top;
    uint32_t prev_scroll_left;
    bool     modified;
    bool     full_redraw;
    int      dirty_row;
    int      dirty_row2;
    bool     status_dirty;
    char     status_msg[48];
};

EditorState g_ed;

uint32_t line_len(uint32_t r) {
    uint32_t n = 0;
    while (n < MAX_COLS && g_ed.lines[r][n] != '\0') ++n;
    return n;
}

void u32_to_dec(uint32_t v, char* buf, uint32_t sz) {
    char tmp[16];
    uint32_t n = 0;
    if (v == 0) tmp[n++] = '0';
    else while (v > 0 && n < sizeof(tmp)) { tmp[n++] = static_cast<char>('0' + (v % 10)); v /= 10; }
    uint32_t out = 0;
    while (n > 0 && out + 1 < sz) buf[out++] = tmp[--n];
    buf[out] = '\0';
}

void set_status(const char* s) {
    uint32_t i = 0;
    while (i + 1 < sizeof(g_ed.status_msg) && s[i] != '\0') {
        g_ed.status_msg[i] = s[i];
        ++i;
    }
    g_ed.status_msg[i] = '\0';
}

void build_pos_status(char* out, uint32_t sz) {
    char ln[16], col[16];
    u32_to_dec(g_ed.cur_row + 1, ln, sizeof(ln));
    u32_to_dec(g_ed.cur_col + 1, col, sizeof(col));
    uint32_t p = 0;
    auto app = [&](const char* s) {
        for (uint32_t i = 0; s[i] != '\0' && p + 1 < sz; ++i) out[p++] = s[i];
    };
    app(g_ed.status_msg);
    app("  |  Ln ");
    app(ln);
    app(", Col ");
    app(col);
    out[p] = '\0';
}

void load_from_node(const vfs::Node* node) {
    for (uint32_t r = 0; r < MAX_LINES; ++r) g_ed.lines[r][0] = '\0';
    g_ed.num_lines        = 1;
    g_ed.cur_row          = 0;
    g_ed.cur_col          = 0;
    g_ed.prev_row         = 0;
    g_ed.scroll_top       = 0;
    g_ed.scroll_left      = 0;
    g_ed.prev_scroll_top  = 0;
    g_ed.prev_scroll_left = 0;
    g_ed.modified         = false;
    g_ed.full_redraw      = true;
    g_ed.dirty_row        = -1;
    g_ed.dirty_row2       = -1;
    g_ed.status_dirty     = true;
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
    g_ed.full_redraw  = true;
    g_ed.status_dirty = true;
}

uint32_t get_view_cols(const boot::DetectedFirmware& fw) {
    if (fw.is_uefi && fw.has_gop) {
        const uint32_t usable = (fb::width() > 32) ? (fb::width() - 32) : 640;
        const uint32_t c = usable / 18;
        return (c > 20) ? c : 20;
    }
    return VGA_COLS;
}

uint32_t get_view_rows(const boot::DetectedFirmware& fw) {
    if (fw.is_uefi && fw.has_gop) {
        const uint32_t usable = (fb::height() > 80) ? (fb::height() - 80) : 320;
        const uint32_t r = usable / 20;
        return (r > 5) ? r : 5;
    }
    return VGA_ROWS;
}

// Flicker-free VGA renderer: overwrites every cell in-place without calling vga::clear()
void render_vga(const char* abs_path) {
    char row_buf[VGA_COLS + 1];

    // Row 0: top header bar
    for (uint32_t i = 0; i < VGA_COLS; ++i) row_buf[i] = ' ';
    row_buf[VGA_COLS] = '\0';
    const char* title = " HudsonOS nano | ";
    uint32_t pos = 0;
    for (uint32_t i = 0; title[i] != '\0' && pos < VGA_COLS; ++i) row_buf[pos++] = title[i];
    for (uint32_t i = 0; abs_path[i] != '\0' && pos < 60; ++i) row_buf[pos++] = abs_path[i];
    const char* mod = g_ed.modified ? " [Modified]" : "";
    for (uint32_t i = 0; mod[i] != '\0' && pos < VGA_COLS; ++i) row_buf[pos++] = mod[i];
    vga::write_at(0, 0, row_buf, vga::Color::Black, vga::Color::LightGray);

    // Content rows 1..VGA_ROWS (horizontal + vertical window)
    for (uint32_t vr = 0; vr < VGA_ROWS; ++vr) {
        const uint32_t r = g_ed.scroll_top + vr;
        for (uint32_t c = 0; c < VGA_COLS; ++c) row_buf[c] = ' ';
        row_buf[VGA_COLS] = '\0';
        if (r < g_ed.num_lines) {
            const uint32_t len = line_len(r);
            if (g_ed.scroll_left < len) {
                for (uint32_t c = 0; c < VGA_COLS && (g_ed.scroll_left + c) < len; ++c) {
                    row_buf[c] = g_ed.lines[r][g_ed.scroll_left + c];
                }
            }
        }
        vga::write_at(0, 1 + vr, row_buf, vga::Color::White, vga::Color::Black);
    }

    // Highlight cursor cell & sync hardware VGA cursor
    if (g_ed.cur_row >= g_ed.scroll_top && g_ed.cur_row < g_ed.scroll_top + VGA_ROWS &&
        g_ed.cur_col >= g_ed.scroll_left && g_ed.cur_col < g_ed.scroll_left + VGA_COLS) {
        const uint32_t vr  = g_ed.cur_row - g_ed.scroll_top;
        const uint32_t vc  = g_ed.cur_col - g_ed.scroll_left;
        const uint32_t len = line_len(g_ed.cur_row);
        char ch[2] = {(g_ed.cur_col < len) ? g_ed.lines[g_ed.cur_row][g_ed.cur_col] : ' ', '\0'};
        vga::write_at(vc, 1 + vr, ch, vga::Color::Black, vga::Color::Yellow);
        vga::set_cursor(vc, 1 + vr);
    }

    // Row 23: status + line/col
    char st_line[96];
    build_pos_status(st_line, sizeof(st_line));
    for (uint32_t i = 0; i < VGA_COLS; ++i) row_buf[i] = ' ';
    for (uint32_t i = 0; st_line[i] != '\0' && i < VGA_COLS; ++i) row_buf[i] = st_line[i];
    row_buf[VGA_COLS] = '\0';
    vga::write_at(0, 23, row_buf, vga::Color::LightCyan, vga::Color::Black);

    // Row 24: shortcut bar
    for (uint32_t i = 0; i < VGA_COLS; ++i) row_buf[i] = ' ';
    const char* help = " ^S Save   ^X Exit   Arrows Scroll/Move   Enter Newline   Bksp Delete";
    for (uint32_t i = 0; help[i] != '\0' && i < VGA_COLS; ++i) row_buf[i] = help[i];
    row_buf[VGA_COLS] = '\0';
    vga::write_at(0, 24, row_buf, vga::Color::Black, vga::Color::LightGray);
}

void render_gop_row(uint32_t vr, uint32_t view_cols) {
    constexpr uint32_t TOP_Y  = 40;
    constexpr uint32_t ROW_H  = 20;
    constexpr uint32_t COL_W  = 18;
    constexpr uint32_t LEFT_X = 16;

    const uint32_t ry = TOP_Y + vr * ROW_H;
    fb::fill_rect(0, ry, fb::width(), ROW_H, 0x10, 0x16, 0x22);

    const uint32_t r = g_ed.scroll_top + vr;
    if (r < g_ed.num_lines) {
        char slice[MAX_COLS + 1];
        const uint32_t len = line_len(r);
        uint32_t n = 0;
        if (g_ed.scroll_left < len) {
            while (n < view_cols && (g_ed.scroll_left + n) < len) {
                slice[n] = g_ed.lines[r][g_ed.scroll_left + n];
                ++n;
            }
        }
        slice[n] = '\0';
        if (n > 0) {
            fb::draw_text(LEFT_X, ry, slice, 0xE8, 0xEE, 0xF8, 2);
        }
    }

    if (r == g_ed.cur_row &&
        g_ed.cur_col >= g_ed.scroll_left && g_ed.cur_col < g_ed.scroll_left + view_cols) {
        const uint32_t vc = g_ed.cur_col - g_ed.scroll_left;
        const uint32_t cx = LEFT_X + vc * COL_W;
        fb::fill_rect(cx, ry + 15, 16, 3, 0x60, 0xE0, 0xFF);
    }
}

void render_gop_status() {
    const uint32_t bot_y = fb::height() - 32;
    const uint32_t st_x  = (fb::width() > 420) ? (fb::width() - 410) : 16;
    fb::fill_rect(st_x, bot_y, fb::width() - st_x, 32, 0x28, 0x38, 0x52);
    char st_line[96];
    build_pos_status(st_line, sizeof(st_line));
    fb::draw_text(st_x, bot_y + 8, st_line, 0x90, 0xF0, 0x90, 2);
}

// Fast partial GOP renderer: repaints only changed row(s) instead of all rows
void render_gop(const char* abs_path, uint32_t view_cols, uint32_t view_rows) {
    if (g_ed.full_redraw) {
        // Top bar
        fb::fill_rect(0, 0, fb::width(), 32, 0x28, 0x38, 0x52);
        fb::draw_text(16, 8, "HudsonOS nano |", 0xFF, 0xFF, 0xFF, 2);
        fb::draw_text(296, 8, abs_path, 0x80, 0xE0, 0xFF, 2);
        if (g_ed.modified) {
            fb::draw_text(fb::width() - 190, 8, "[Modified]", 0xFF, 0xD0, 0x60, 2);
        }

        for (uint32_t vr = 0; vr < view_rows; ++vr) {
            render_gop_row(vr, view_cols);
        }

        // Bottom shortcut bar
        const uint32_t bot_y = fb::height() - 32;
        fb::fill_rect(0, bot_y, fb::width(), 32, 0x28, 0x38, 0x52);
        fb::draw_text(16, bot_y + 8, "^S Save   ^X Exit   Arrows Scroll/Move", 0xFF, 0xFF, 0xFF, 2);
        render_gop_status();
    } else {
        if (g_ed.dirty_row >= 0) {
            const uint32_t r = static_cast<uint32_t>(g_ed.dirty_row);
            if (r >= g_ed.scroll_top && r < g_ed.scroll_top + view_rows) {
                render_gop_row(r - g_ed.scroll_top, view_cols);
            }
        }
        if (g_ed.dirty_row2 >= 0 && g_ed.dirty_row2 != g_ed.dirty_row) {
            const uint32_t r = static_cast<uint32_t>(g_ed.dirty_row2);
            if (r >= g_ed.scroll_top && r < g_ed.scroll_top + view_rows) {
                render_gop_row(r - g_ed.scroll_top, view_cols);
            }
        }
        if (g_ed.status_dirty) {
            render_gop_status();
        }
    }
}

void render(const boot::DetectedFirmware& fw, const char* abs_path, uint32_t view_cols, uint32_t view_rows) {
    if (fw.is_uefi && fw.has_gop) {
        render_gop(abs_path, view_cols, view_rows);
    } else {
        render_vga(abs_path);
    }
    g_ed.full_redraw  = false;
    g_ed.dirty_row    = -1;
    g_ed.dirty_row2   = -1;
    g_ed.status_dirty = false;
}

void mark_row(uint32_t r) {
    if (g_ed.dirty_row < 0) {
        g_ed.dirty_row = static_cast<int>(r);
    } else if (g_ed.dirty_row != static_cast<int>(r)) {
        g_ed.dirty_row2 = static_cast<int>(r);
    }
    g_ed.status_dirty = true;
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
    mark_row(g_ed.cur_row);
}

void insert_newline() {
    if (g_ed.num_lines >= MAX_LINES) return;
    for (uint32_t r = g_ed.num_lines; r > g_ed.cur_row + 1; --r) {
        for (uint32_t c = 0; c <= MAX_COLS; ++c) {
            g_ed.lines[r][c] = g_ed.lines[r - 1][c];
        }
    }
    ++g_ed.num_lines;

    const uint32_t len = line_len(g_ed.cur_row);
    uint32_t nc = 0;
    for (uint32_t c = g_ed.cur_col; c <= len; ++c) {
        g_ed.lines[g_ed.cur_row + 1][nc++] = g_ed.lines[g_ed.cur_row][c];
    }
    g_ed.lines[g_ed.cur_row][g_ed.cur_col] = '\0';

    ++g_ed.cur_row;
    g_ed.cur_col      = 0;
    g_ed.modified     = true;
    g_ed.full_redraw  = true;
    g_ed.status_dirty = true;
}

void handle_backspace() {
    if (g_ed.cur_col > 0) {
        const uint32_t len = line_len(g_ed.cur_row);
        for (uint32_t c = g_ed.cur_col - 1; c < len; ++c) {
            g_ed.lines[g_ed.cur_row][c] = g_ed.lines[g_ed.cur_row][c + 1];
        }
        --g_ed.cur_col;
        g_ed.modified = true;
        mark_row(g_ed.cur_row);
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
        g_ed.cur_col      = prev_len;
        g_ed.modified     = true;
        g_ed.full_redraw  = true;
        g_ed.status_dirty = true;
    }
}

void clamp_scroll(uint32_t view_cols, uint32_t view_rows) {
    const uint32_t len = line_len(g_ed.cur_row);
    if (g_ed.cur_col > len) g_ed.cur_col = len;

    // Vertical scroll window
    if (g_ed.cur_row < g_ed.scroll_top) {
        g_ed.scroll_top = g_ed.cur_row;
    } else if (g_ed.cur_row >= g_ed.scroll_top + view_rows) {
        g_ed.scroll_top = g_ed.cur_row - view_rows + 1;
    }

    // Horizontal scroll window
    if (g_ed.cur_col < g_ed.scroll_left) {
        g_ed.scroll_left = g_ed.cur_col;
    } else if (g_ed.cur_col >= g_ed.scroll_left + view_cols) {
        g_ed.scroll_left = g_ed.cur_col - view_cols + 1;
    }

    if (g_ed.scroll_top != g_ed.prev_scroll_top || g_ed.scroll_left != g_ed.prev_scroll_left) {
        g_ed.full_redraw      = true;
        g_ed.prev_scroll_top  = g_ed.scroll_top;
        g_ed.prev_scroll_left = g_ed.scroll_left;
    }
}

} // namespace

void open(uint32_t file_node_id, const boot::DetectedFirmware& fw) {
    const vfs::Node* node = vfs::get_node(file_node_id);
    if (node == nullptr || node->type != vfs::NodeType::File) return;

    char abs_path[128];
    vfs::get_abs_path(file_node_id, abs_path, sizeof(abs_path));

    const uint32_t view_cols = get_view_cols(fw);
    const uint32_t view_rows = get_view_rows(fw);

    load_from_node(node);

    if (fw.is_uefi && fw.has_gop) {
        fb::clear(0x10, 0x16, 0x22);
    }

    render(fw, abs_path, view_cols, view_rows);

    Message poll_req{};
    Message poll_rep{};
    poll_req.tag = OP_POLL_CHAR;

    for (;;) {
        if (ipc::call(EP_KEYBOARD, TASK_INIT, poll_req, poll_rep) == ipc::Status::Ok &&
            poll_rep.tag == OP_CHAR) {
            const int key = static_cast<int>(poll_rep.args[0]);
            g_ed.prev_row = g_ed.cur_row;

            if (key == keyboard::KEY_CTRL_X) {
                break;
            }
            if (key == keyboard::KEY_CTRL_S) {
                save_to_node(file_node_id);
            } else if (key == keyboard::KEY_UP) {
                if (g_ed.cur_row > 0) {
                    --g_ed.cur_row;
                    mark_row(g_ed.prev_row);
                    mark_row(g_ed.cur_row);
                }
            } else if (key == keyboard::KEY_DOWN) {
                if (g_ed.cur_row + 1 < g_ed.num_lines) {
                    ++g_ed.cur_row;
                    mark_row(g_ed.prev_row);
                    mark_row(g_ed.cur_row);
                }
            } else if (key == keyboard::KEY_LEFT) {
                if (g_ed.cur_col > 0) {
                    --g_ed.cur_col;
                    mark_row(g_ed.cur_row);
                }
            } else if (key == keyboard::KEY_RIGHT) {
                if (g_ed.cur_col < line_len(g_ed.cur_row)) {
                    ++g_ed.cur_col;
                    mark_row(g_ed.cur_row);
                }
            } else if (key == '\n') {
                insert_newline();
            } else if (key == '\b') {
                handle_backspace();
            } else if (key == '\t') {
                for (int t = 0; t < 4; ++t) insert_char(' ');
            } else if (key >= ' ' && key <= '~') {
                insert_char(static_cast<char>(key));
            }

            if (g_ed.full_redraw || g_ed.dirty_row >= 0 || g_ed.status_dirty) {
                clamp_scroll(view_cols, view_rows);
                render(fw, abs_path, view_cols, view_rows);
            }
        } else {
            asm volatile("pause");
        }
    }
}

} // namespace hudson::services::editor
