#include "micropython.hpp"
#include "../kernel/core/ipc.hpp"
#include "../kernel/core/types.hpp"

namespace hudson::services::micropython {

namespace {

// ============================================================================
// Minimal freestanding helpers
// ============================================================================
void out_str(const char* s, uint64_t color_hint = 0) {
    (void)ipc::call_write_str(EP_SERIAL, TASK_INIT, s);
    Message req{};
    Message rep{};
    req.tag     = OP_WRITE_PTR;
    req.flags   = 0xFFFFFFFFu;
    req.length  = str_len(s);
    req.args[0] = reinterpret_cast<uint64_t>(s);
    req.args[1] = req.length;
    req.args[2] = color_hint;
    (void)ipc::call(EP_DISPLAY, TASK_INIT, req, rep);
}

void out_char(char ch) {
    Message req{};
    Message rep{};
    req.tag     = OP_PUT_CHAR;
    req.args[0] = static_cast<uint64_t>(static_cast<uint8_t>(ch));
    (void)ipc::call(EP_DISPLAY, TASK_INIT, req, rep);
    (void)ipc::call(EP_SERIAL, TASK_INIT, req, rep);
}

void i64_to_str(int64_t v, char* buf, uint32_t sz) {
    char tmp[32];
    uint32_t n = 0;
    bool neg = false;
    uint64_t uv = 0;
    if (v < 0) {
        neg = true;
        uv  = static_cast<uint64_t>(-(v + 1)) + 1ULL;
    } else {
        uv = static_cast<uint64_t>(v);
    }
    if (uv == 0) {
        tmp[n++] = '0';
    } else {
        while (uv > 0 && n < sizeof(tmp)) {
            tmp[n++] = static_cast<char>('0' + (uv % 10ULL));
            uv /= 10ULL;
        }
    }
    uint32_t out = 0;
    if (neg && out + 1 < sz) buf[out++] = '-';
    while (n > 0 && out + 1 < sz) buf[out++] = tmp[--n];
    buf[out] = '\0';
}

bool eq_str(const char* a, const char* b) {
    uint32_t i = 0;
    while (a[i] != '\0' && b[i] != '\0') {
        if (a[i] != b[i]) return false;
        ++i;
    }
    return a[i] == b[i];
}

void copy_str(char* dst, const char* src, uint32_t max_len) {
    uint32_t i = 0;
    while (i + 1 < max_len && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

// ============================================================================
// Runtime Values (static pools, zero heap allocation)
// ============================================================================
enum class ValType : uint8_t {
    None = 0,
    Bool = 1,
    Int  = 2,
    Str  = 3,
    List = 4,
};

constexpr uint32_t MAX_STR_LEN   = 128;
constexpr uint32_t MAX_LIST_LEN  = 16;
constexpr uint32_t MAX_VARS      = 48;
constexpr uint32_t MAX_FUNCS     = 16;
constexpr uint32_t MAX_FRAMES    = 8;
constexpr uint32_t MAX_LINES     = 128;
constexpr uint32_t MAX_LINE_LEN  = 128;

struct Value {
    ValType type;
    int64_t num; // Int or Bool (0/1) or List length
    char    str[MAX_STR_LEN];
    int64_t list_items[MAX_LIST_LEN]; // integer list items for range/lists
};

struct VarSlot {
    char  name[32];
    Value val;
    bool  used;
};

struct FuncDef {
    char     name[32];
    char     params[4][32];
    uint32_t param_count;
    uint32_t body_start;
    uint32_t body_end;
    uint32_t body_indent;
    bool     used;
};

struct LineInfo {
    char     text[MAX_LINE_LEN];
    uint32_t indent;
    bool     blank;
};

struct Runtime {
    LineInfo lines[MAX_LINES];
    uint32_t num_lines;

    VarSlot  globals[MAX_VARS];
    VarSlot  frames[MAX_FRAMES][MAX_VARS];
    uint32_t frame_depth;

    FuncDef  funcs[MAX_FUNCS];

    bool     has_error;
    bool     returning;
    bool     breaking;
    bool     continuing;
    Value    return_val;
};

Runtime g_rt;

void report_error(uint32_t line_idx, const char* msg) {
    if (g_rt.has_error) return;
    g_rt.has_error = true;
    char lnum[16];
    i64_to_str(static_cast<int64_t>(line_idx + 1), lnum, sizeof(lnum));
    out_str("MicroPython Error (line ", 2);
    out_str(lnum, 2);
    out_str("): ", 2);
    out_str(msg, 2);
    out_str("\n", 2);
}

Value make_none() {
    Value v{};
    v.type = ValType::None;
    return v;
}

Value make_bool(bool b) {
    Value v{};
    v.type = ValType::Bool;
    v.num  = b ? 1 : 0;
    return v;
}

Value make_int(int64_t n) {
    Value v{};
    v.type = ValType::Int;
    v.num  = n;
    return v;
}

Value make_str(const char* s) {
    Value v{};
    v.type = ValType::Str;
    copy_str(v.str, s, MAX_STR_LEN);
    return v;
}

bool is_truthy(const Value& v) {
    switch (v.type) {
        case ValType::None: return false;
        case ValType::Bool: return v.num != 0;
        case ValType::Int:  return v.num != 0;
        case ValType::Str:  return v.str[0] != '\0';
        case ValType::List: return v.num > 0;
    }
    return false;
}

void val_to_str(const Value& v, char* out, uint32_t sz) {
    switch (v.type) {
        case ValType::None: copy_str(out, "None", sz); break;
        case ValType::Bool: copy_str(out, v.num ? "True" : "False", sz); break;
        case ValType::Int:  i64_to_str(v.num, out, sz); break;
        case ValType::Str:  copy_str(out, v.str, sz); break;
        case ValType::List: {
            uint32_t p = 0;
            if (p + 1 < sz) out[p++] = '[';
            for (int64_t i = 0; i < v.num && i < MAX_LIST_LEN; ++i) {
                if (i > 0 && p + 2 < sz) {
                    out[p++] = ',';
                    out[p++] = ' ';
                }
                char tmp[24];
                i64_to_str(v.list_items[i], tmp, sizeof(tmp));
                for (uint32_t k = 0; tmp[k] != '\0' && p + 1 < sz; ++k) {
                    out[p++] = tmp[k];
                }
            }
            if (p + 1 < sz) out[p++] = ']';
            out[p] = '\0';
            break;
        }
    }
}

VarSlot* find_var(const char* name) {
    if (g_rt.frame_depth > 0) {
        VarSlot* locals = g_rt.frames[g_rt.frame_depth - 1];
        for (uint32_t i = 0; i < MAX_VARS; ++i) {
            if (locals[i].used && eq_str(locals[i].name, name)) return &locals[i];
        }
    }
    for (uint32_t i = 0; i < MAX_VARS; ++i) {
        if (g_rt.globals[i].used && eq_str(g_rt.globals[i].name, name)) return &g_rt.globals[i];
    }
    return nullptr;
}

void set_var(const char* name, const Value& val) {
    VarSlot* table = (g_rt.frame_depth > 0) ? g_rt.frames[g_rt.frame_depth - 1] : g_rt.globals;
    for (uint32_t i = 0; i < MAX_VARS; ++i) {
        if (table[i].used && eq_str(table[i].name, name)) {
            table[i].val = val;
            return;
        }
    }
    for (uint32_t i = 0; i < MAX_VARS; ++i) {
        if (!table[i].used) {
            table[i].used = true;
            copy_str(table[i].name, name, sizeof(table[i].name));
            table[i].val = val;
            return;
        }
    }
}

// ============================================================================
// Expression Parser & Evaluator
// ============================================================================
struct ExprParser {
    const char* p;
    uint32_t    line_idx;

    void skip_ws() {
        while (*p == ' ' || *p == '\t') ++p;
    }

    bool match_kw(const char* kw) {
        skip_ws();
        uint32_t len = 0;
        while (kw[len] != '\0') {
            if (p[len] != kw[len]) return false;
            ++len;
        }
        const char next = p[len];
        if ((next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z') ||
            (next >= '0' && next <= '9') || next == '_') {
            return false;
        }
        p += len;
        return true;
    }

    bool match_op(const char* op) {
        skip_ws();
        uint32_t len = 0;
        while (op[len] != '\0') {
            if (p[len] != op[len]) return false;
            ++len;
        }
        p += len;
        return true;
    }

    Value parse_expr();
    Value parse_or();
    Value parse_and();
    Value parse_not();
    Value parse_cmp();
    Value parse_add();
    Value parse_mul();
    Value parse_unary();
    Value parse_primary();
};

void exec_block(uint32_t start, uint32_t end, uint32_t indent);

Value call_function(const char* name, Value* args, uint32_t argc, uint32_t line_idx) {
    if (eq_str(name, "print")) {
        char buf[MAX_STR_LEN];
        for (uint32_t i = 0; i < argc; ++i) {
            if (i > 0) out_str(" ");
            val_to_str(args[i], buf, sizeof(buf));
            out_str(buf);
        }
        out_str("\n");
        return make_none();
    }

    if (eq_str(name, "len")) {
        if (argc != 1) {
            report_error(line_idx, "len() takes 1 argument");
            return make_none();
        }
        if (args[0].type == ValType::Str)  return make_int(str_len(args[0].str));
        if (args[0].type == ValType::List) return make_int(args[0].num);
        report_error(line_idx, "len() unsupported type");
        return make_none();
    }

    if (eq_str(name, "str")) {
        if (argc != 1) return make_str("");
        char buf[MAX_STR_LEN];
        val_to_str(args[0], buf, sizeof(buf));
        return make_str(buf);
    }

    if (eq_str(name, "int")) {
        if (argc != 1) return make_int(0);
        if (args[0].type == ValType::Int || args[0].type == ValType::Bool) {
            return make_int(args[0].num);
        }
        if (args[0].type == ValType::Str) {
            const char* s = args[0].str;
            int64_t sign  = 1;
            if (*s == '-') { sign = -1; ++s; }
            int64_t val = 0;
            while (*s >= '0' && *s <= '9') {
                val = val * 10 + (*s - '0');
                ++s;
            }
            return make_int(val * sign);
        }
        return make_int(0);
    }

    if (eq_str(name, "range")) {
        int64_t start = 0, stop = 0, step = 1;
        if (argc == 1) {
            stop = args[0].num;
        } else if (argc >= 2) {
            start = args[0].num;
            stop  = args[1].num;
            if (argc >= 3 && args[2].num != 0) step = args[2].num;
        }
        Value list{};
        list.type = ValType::List;
        list.num  = 0;
        for (int64_t v = start; (step > 0 ? v < stop : v > stop) && list.num < MAX_LIST_LEN; v += step) {
            list.list_items[list.num++] = v;
        }
        return list;
    }

    if (eq_str(name, "input")) {
        if (argc >= 1) {
            char prompt[MAX_STR_LEN];
            val_to_str(args[0], prompt, sizeof(prompt));
            out_str(prompt);
        }
        char buf[MAX_STR_LEN];
        uint32_t len = 0;
        Message poll_req{};
        Message poll_rep{};
        poll_req.tag = OP_POLL_CHAR;
        for (;;) {
            if (ipc::call(EP_KEYBOARD, TASK_INIT, poll_req, poll_rep) == ipc::Status::Ok &&
                poll_rep.tag == OP_CHAR) {
                const int key = static_cast<int>(poll_rep.args[0]);
                if (key == '\n') {
                    out_char('\n');
                    break;
                }
                if (key == '\b') {
                    if (len > 0) {
                        --len;
                        out_char('\b');
                    }
                } else if (key >= ' ' && key <= '~') {
                    if (len + 1 < sizeof(buf)) {
                        buf[len++] = static_cast<char>(key);
                        out_char(static_cast<char>(key));
                    }
                }
            } else {
                asm volatile("pause");
            }
        }
        buf[len] = '\0';
        return make_str(buf);
    }

    // User-defined function
    for (uint32_t f = 0; f < MAX_FUNCS; ++f) {
        if (g_rt.funcs[f].used && eq_str(g_rt.funcs[f].name, name)) {
            if (g_rt.frame_depth >= MAX_FRAMES) {
                report_error(line_idx, "recursion limit exceeded");
                return make_none();
            }
            const FuncDef& fn = g_rt.funcs[f];
            VarSlot* frame = g_rt.frames[g_rt.frame_depth++];
            for (uint32_t i = 0; i < MAX_VARS; ++i) frame[i].used = false;
            for (uint32_t i = 0; i < fn.param_count && i < argc; ++i) {
                set_var(fn.params[i], args[i]);
            }
            g_rt.returning  = false;
            g_rt.return_val = make_none();
            exec_block(fn.body_start, fn.body_end, fn.body_indent);
            Value ret = g_rt.returning ? g_rt.return_val : make_none();
            g_rt.returning = false;
            --g_rt.frame_depth;
            return ret;
        }
    }

    report_error(line_idx, "undefined function");
    return make_none();
}

Value ExprParser::parse_expr() { return parse_or(); }

Value ExprParser::parse_or() {
    Value left = parse_and();
    while (!g_rt.has_error && match_kw("or")) {
        Value right = parse_and();
        left = make_bool(is_truthy(left) || is_truthy(right));
    }
    return left;
}

Value ExprParser::parse_and() {
    Value left = parse_not();
    while (!g_rt.has_error && match_kw("and")) {
        Value right = parse_not();
        left = make_bool(is_truthy(left) && is_truthy(right));
    }
    return left;
}

Value ExprParser::parse_not() {
    if (match_kw("not")) {
        return make_bool(!is_truthy(parse_not()));
    }
    return parse_cmp();
}

Value ExprParser::parse_cmp() {
    Value left = parse_add();
    while (!g_rt.has_error) {
        if (match_op("==")) {
            Value r = parse_add();
            left = make_bool((left.type == ValType::Str && r.type == ValType::Str)
                                 ? eq_str(left.str, r.str)
                                 : (left.num == r.num && left.type == r.type));
        } else if (match_op("!=")) {
            Value r = parse_add();
            left = make_bool((left.type == ValType::Str && r.type == ValType::Str)
                                 ? !eq_str(left.str, r.str)
                                 : (left.num != r.num || left.type != r.type));
        } else if (match_op("<=")) {
            left = make_bool(left.num <= parse_add().num);
        } else if (match_op(">=")) {
            left = make_bool(left.num >= parse_add().num);
        } else if (match_op("<")) {
            left = make_bool(left.num < parse_add().num);
        } else if (match_op(">")) {
            left = make_bool(left.num > parse_add().num);
        } else {
            break;
        }
    }
    return left;
}

Value ExprParser::parse_add() {
    Value left = parse_mul();
    while (!g_rt.has_error) {
        if (match_op("+")) {
            Value r = parse_mul();
            if (left.type == ValType::Str || r.type == ValType::Str) {
                char a[MAX_STR_LEN], b[MAX_STR_LEN], out[MAX_STR_LEN];
                val_to_str(left, a, sizeof(a));
                val_to_str(r, b, sizeof(b));
                uint32_t pos = 0;
                for (uint32_t i = 0; a[i] != '\0' && pos + 1 < sizeof(out); ++i) out[pos++] = a[i];
                for (uint32_t i = 0; b[i] != '\0' && pos + 1 < sizeof(out); ++i) out[pos++] = b[i];
                out[pos] = '\0';
                left = make_str(out);
            } else {
                left = make_int(left.num + r.num);
            }
        } else if (match_op("-")) {
            Value r = parse_mul();
            left = make_int(left.num - r.num);
        } else {
            break;
        }
    }
    return left;
}

Value ExprParser::parse_mul() {
    Value left = parse_unary();
    while (!g_rt.has_error) {
        if (match_op("*")) {
            left = make_int(left.num * parse_unary().num);
        } else if (match_op("//") || match_op("/")) {
            const int64_t d = parse_unary().num;
            if (d == 0) {
                report_error(line_idx, "division by zero");
                return make_none();
            }
            left = make_int(left.num / d);
        } else if (match_op("%")) {
            const int64_t d = parse_unary().num;
            if (d == 0) {
                report_error(line_idx, "modulo by zero");
                return make_none();
            }
            left = make_int(left.num % d);
        } else {
            break;
        }
    }
    return left;
}

Value ExprParser::parse_unary() {
    if (match_op("-")) {
        return make_int(-parse_unary().num);
    }
    if (match_op("+")) {
        return make_int(parse_unary().num);
    }
    return parse_primary();
}

Value ExprParser::parse_primary() {
    skip_ws();
    if (*p == '(') {
        ++p;
        Value v = parse_expr();
        if (!match_op(")")) report_error(line_idx, "expected ')'");
        return v;
    }

    if (*p == '[') {
        ++p;
        Value list{};
        list.type = ValType::List;
        list.num  = 0;
        skip_ws();
        while (*p != '\0' && *p != ']') {
            Value item = parse_expr();
            if (list.num < MAX_LIST_LEN) {
                list.list_items[list.num++] = item.num;
            }
            if (!match_op(",")) break;
        }
        if (!match_op("]")) report_error(line_idx, "expected ']'");
        return list;
    }

    if (*p == '"' || *p == '\'') {
        const char quote = *p++;
        char buf[MAX_STR_LEN];
        uint32_t i = 0;
        while (*p != '\0' && *p != quote) {
            if (*p == '\\' && p[1] != '\0') {
                ++p;
                char esc = *p++;
                if (esc == 'n') esc = '\n';
                else if (esc == 't') esc = '\t';
                if (i + 1 < sizeof(buf)) buf[i++] = esc;
            } else {
                if (i + 1 < sizeof(buf)) buf[i++] = *p;
                ++p;
            }
        }
        if (*p == quote) ++p;
        buf[i] = '\0';
        return make_str(buf);
    }

    if (*p >= '0' && *p <= '9') {
        int64_t val = 0;
        while (*p >= '0' && *p <= '9') {
            val = val * 10 + (*p - '0');
            ++p;
        }
        return make_int(val);
    }

    if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || *p == '_') {
        char ident[32];
        uint32_t i = 0;
        while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
               (*p >= '0' && *p <= '9') || *p == '_') {
            if (i + 1 < sizeof(ident)) ident[i++] = *p;
            ++p;
        }
        ident[i] = '\0';

        if (eq_str(ident, "True"))  return make_bool(true);
        if (eq_str(ident, "False")) return make_bool(false);
        if (eq_str(ident, "None"))  return make_none();

        if (match_op("(")) {
            Value args[8];
            uint32_t argc = 0;
            skip_ws();
            while (*p != '\0' && *p != ')') {
                if (argc < 8) args[argc++] = parse_expr();
                else (void)parse_expr();
                if (!match_op(",")) break;
            }
            if (!match_op(")")) report_error(line_idx, "expected ')'");
            return call_function(ident, args, argc, line_idx);
        }

        if (match_op("[")) {
            Value idx = parse_expr();
            if (!match_op("]")) report_error(line_idx, "expected ']'");
            VarSlot* slot = find_var(ident);
            if (slot != nullptr && slot->val.type == ValType::List &&
                idx.num >= 0 && idx.num < slot->val.num) {
                return make_int(slot->val.list_items[idx.num]);
            }
            if (slot != nullptr && slot->val.type == ValType::Str &&
                idx.num >= 0 && idx.num < static_cast<int64_t>(str_len(slot->val.str))) {
                char s[2] = {slot->val.str[idx.num], '\0'};
                return make_str(s);
            }
            return make_none();
        }

        VarSlot* slot = find_var(ident);
        if (slot == nullptr) {
            report_error(line_idx, "undefined variable");
            return make_none();
        }
        return slot->val;
    }

    report_error(line_idx, "unexpected token");
    return make_none();
}

// ============================================================================
// Block & Statement Execution
// ============================================================================
uint32_t find_block_end(uint32_t header_line, uint32_t parent_indent, uint32_t& out_body_indent) {
    uint32_t idx = header_line + 1;
    out_body_indent = 0;
    while (idx < g_rt.num_lines && g_rt.lines[idx].blank) ++idx;
    if (idx >= g_rt.num_lines || g_rt.lines[idx].indent <= parent_indent) {
        return header_line + 1;
    }
    out_body_indent = g_rt.lines[idx].indent;
    while (idx < g_rt.num_lines) {
        if (!g_rt.lines[idx].blank && g_rt.lines[idx].indent < out_body_indent) {
            break;
        }
        ++idx;
    }
    return idx;
}

bool starts_with_kw(const char* s, const char* kw) {
    uint32_t i = 0;
    while (kw[i] != '\0') {
        if (s[i] != kw[i]) return false;
        ++i;
    }
    const char next = s[i];
    return next == ' ' || next == '\t' || next == ':' || next == '\0';
}

void exec_block(uint32_t start, uint32_t end, uint32_t indent) {
    uint32_t i = start;
    while (i < end && !g_rt.has_error && !g_rt.returning && !g_rt.breaking && !g_rt.continuing) {
        const LineInfo& ln = g_rt.lines[i];
        if (ln.blank) {
            ++i;
            continue;
        }
        if (ln.indent != indent) {
            report_error(i, "indentation error");
            return;
        }

        const char* s = ln.text;

        if (starts_with_kw(s, "pass")) {
            ++i;
            continue;
        }
        if (starts_with_kw(s, "break")) {
            g_rt.breaking = true;
            return;
        }
        if (starts_with_kw(s, "continue")) {
            g_rt.continuing = true;
            return;
        }
        if (starts_with_kw(s, "return")) {
            const char* rest = s + 6;
            while (*rest == ' ' || *rest == '\t') ++rest;
            if (*rest != '\0') {
                ExprParser ep{rest, i};
                g_rt.return_val = ep.parse_expr();
            } else {
                g_rt.return_val = make_none();
            }
            g_rt.returning = true;
            return;
        }

        if (starts_with_kw(s, "def")) {
            const char* p = s + 3;
            while (*p == ' ' || *p == '\t') ++p;
            char fname[32];
            uint32_t fi = 0;
            while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                   (*p >= '0' && *p <= '9') || *p == '_') {
                if (fi + 1 < sizeof(fname)) fname[fi++] = *p;
                ++p;
            }
            fname[fi] = '\0';
            while (*p == ' ' || *p == '\t') ++p;
            if (*p != '(') { report_error(i, "expected '(' in def"); return; }
            ++p;

            FuncDef fn{};
            copy_str(fn.name, fname, sizeof(fn.name));
            while (*p != '\0' && *p != ')') {
                while (*p == ' ' || *p == '\t' || *p == ',') ++p;
                if (*p == ')') break;
                uint32_t pi = 0;
                char pname[32];
                while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                       (*p >= '0' && *p <= '9') || *p == '_') {
                    if (pi + 1 < sizeof(pname)) pname[pi++] = *p;
                    ++p;
                }
                pname[pi] = '\0';
                if (pi > 0 && fn.param_count < 4) {
                    copy_str(fn.params[fn.param_count++], pname, 32);
                }
            }
            uint32_t body_indent = 0;
            uint32_t body_end    = find_block_end(i, indent, body_indent);
            fn.body_start        = i + 1;
            fn.body_end          = body_end;
            fn.body_indent       = body_indent;
            fn.used              = true;

            for (uint32_t k = 0; k < MAX_FUNCS; ++k) {
                if (!g_rt.funcs[k].used || eq_str(g_rt.funcs[k].name, fn.name)) {
                    g_rt.funcs[k] = fn;
                    break;
                }
            }
            i = body_end;
            continue;
        }

        if (starts_with_kw(s, "if")) {
            bool taken = false;
            uint32_t cur = i;
            while (cur < end) {
                const char* hs = g_rt.lines[cur].text;
                const bool is_if   = (cur == i);
                const bool is_elif = !is_if && starts_with_kw(hs, "elif");
                const bool is_else = !is_if && starts_with_kw(hs, "else");
                if (!is_if && !is_elif && !is_else) break;

                uint32_t b_indent = 0;
                uint32_t b_end    = find_block_end(cur, indent, b_indent);

                bool cond_ok = false;
                if (!taken) {
                    if (is_else) {
                        cond_ok = true;
                    } else {
                        const char* cond_str = hs + (is_if ? 2 : 4);
                        ExprParser ep{cond_str, cur};
                        cond_ok = is_truthy(ep.parse_expr());
                    }
                }
                if (cond_ok && !g_rt.has_error) {
                    taken = true;
                    exec_block(cur + 1, b_end, b_indent);
                }
                cur = b_end;
                while (cur < end && g_rt.lines[cur].blank) ++cur;
                if (cur >= end || g_rt.lines[cur].indent != indent) break;
                if (!starts_with_kw(g_rt.lines[cur].text, "elif") &&
                    !starts_with_kw(g_rt.lines[cur].text, "else")) {
                    break;
                }
            }
            i = cur;
            continue;
        }

        if (starts_with_kw(s, "while")) {
            uint32_t b_indent = 0;
            uint32_t b_end    = find_block_end(i, indent, b_indent);
            uint32_t guard    = 0;
            while (!g_rt.has_error && !g_rt.returning && guard++ < 100000) {
                ExprParser ep{s + 5, i};
                if (!is_truthy(ep.parse_expr()) || g_rt.has_error) break;
                exec_block(i + 1, b_end, b_indent);
                if (g_rt.breaking) {
                    g_rt.breaking = false;
                    break;
                }
                g_rt.continuing = false;
            }
            i = b_end;
            continue;
        }

        if (starts_with_kw(s, "for")) {
            const char* p = s + 3;
            while (*p == ' ' || *p == '\t') ++p;
            char var[32];
            uint32_t vi = 0;
            while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                   (*p >= '0' && *p <= '9') || *p == '_') {
                if (vi + 1 < sizeof(var)) var[vi++] = *p;
                ++p;
            }
            var[vi] = '\0';
            while (*p == ' ' || *p == '\t') ++p;
            if (!starts_with_kw(p, "in")) { report_error(i, "expected 'in' in for"); return; }
            p += 2;

            ExprParser ep{p, i};
            Value seq = ep.parse_expr();
            uint32_t b_indent = 0;
            uint32_t b_end    = find_block_end(i, indent, b_indent);

            if (seq.type == ValType::List) {
                for (int64_t k = 0; k < seq.num && !g_rt.has_error && !g_rt.returning; ++k) {
                    set_var(var, make_int(seq.list_items[k]));
                    exec_block(i + 1, b_end, b_indent);
                    if (g_rt.breaking) {
                        g_rt.breaking = false;
                        break;
                    }
                    g_rt.continuing = false;
                }
            } else if (seq.type == ValType::Str) {
                for (uint32_t k = 0; seq.str[k] != '\0' && !g_rt.has_error && !g_rt.returning; ++k) {
                    char ch[2] = {seq.str[k], '\0'};
                    set_var(var, make_str(ch));
                    exec_block(i + 1, b_end, b_indent);
                    if (g_rt.breaking) {
                        g_rt.breaking = false;
                        break;
                    }
                    g_rt.continuing = false;
                }
            }
            i = b_end;
            continue;
        }

        // Assignment ("x = expr", "x += expr", "x -= expr") or bare expression
        const char* eq = nullptr;
        bool in_str = false;
        char qchar = 0;
        int paren = 0;
        for (const char* c = s; *c != '\0'; ++c) {
            if (!in_str && (*c == '"' || *c == '\'')) { in_str = true; qchar = *c; }
            else if (in_str && *c == qchar) { in_str = false; }
            else if (!in_str) {
                if (*c == '(' || *c == '[') ++paren;
                else if (*c == ')' || *c == ']') --paren;
                else if (paren == 0 && *c == '=') {
                    if (c[1] != '=' && c > s && c[-1] != '!' && c[-1] != '<' && c[-1] != '>') {
                        eq = c;
                        break;
                    }
                }
            }
        }

        if (eq != nullptr) {
            char aug = 0;
            const char* name_end = eq;
            if (eq > s && (eq[-1] == '+' || eq[-1] == '-' || eq[-1] == '*')) {
                aug = eq[-1];
                --name_end;
            }
            char vname[32];
            uint32_t vi = 0;
            const char* p = s;
            while (p < name_end && *p != ' ' && *p != '\t') {
                if (vi + 1 < sizeof(vname)) vname[vi++] = *p;
                ++p;
            }
            vname[vi] = '\0';

            ExprParser ep{eq + 1, i};
            Value rhs = ep.parse_expr();
            if (!g_rt.has_error) {
                if (aug != 0) {
                    VarSlot* cur_v = find_var(vname);
                    if (cur_v == nullptr) {
                        report_error(i, "undefined variable");
                        return;
                    }
                    if (aug == '+') rhs = make_int(cur_v->val.num + rhs.num);
                    else if (aug == '-') rhs = make_int(cur_v->val.num - rhs.num);
                    else if (aug == '*') rhs = make_int(cur_v->val.num * rhs.num);
                }
                set_var(vname, rhs);
            }
        } else {
            ExprParser ep{s, i};
            (void)ep.parse_expr();
        }
        ++i;
    }
}

void parse_lines(const char* src, uint32_t length) {
    g_rt.num_lines = 0;
    uint32_t pos = 0;
    while (pos < length && g_rt.num_lines < MAX_LINES) {
        LineInfo& ln = g_rt.lines[g_rt.num_lines];
        ln.indent = 0;
        ln.blank  = true;

        // Count leading spaces/tabs
        while (pos < length && (src[pos] == ' ' || src[pos] == '\t')) {
            ln.indent += (src[pos] == '\t') ? 4u : 1u;
            ++pos;
        }

        // Copy up to '#' comment or newline, respecting strings
        uint32_t out = 0;
        bool in_str = false;
        char qchar  = 0;
        while (pos < length && src[pos] != '\n' && src[pos] != '\r') {
            const char ch = src[pos++];
            if (!in_str && ch == '#') {
                while (pos < length && src[pos] != '\n') ++pos;
                break;
            }
            if (!in_str && (ch == '"' || ch == '\'')) {
                in_str = true;
                qchar  = ch;
            } else if (in_str && ch == qchar) {
                in_str = false;
            }
            if (out + 1 < MAX_LINE_LEN) {
                ln.text[out++] = ch;
            }
        }
        if (pos < length && src[pos] == '\r') ++pos;
        if (pos < length && src[pos] == '\n') ++pos;

        while (out > 0 && (ln.text[out - 1] == ' ' || ln.text[out - 1] == '\t')) {
            --out;
        }
        ln.text[out] = '\0';
        ln.blank     = (out == 0);
        ++g_rt.num_lines;
    }
}

} // namespace

bool run_source(const char* source, uint32_t length) {
    g_rt.num_lines   = 0;
    g_rt.frame_depth = 0;
    g_rt.has_error   = false;
    g_rt.returning   = false;
    g_rt.breaking    = false;
    g_rt.continuing  = false;
    for (uint32_t i = 0; i < MAX_VARS; ++i) g_rt.globals[i].used = false;
    for (uint32_t i = 0; i < MAX_FUNCS; ++i) g_rt.funcs[i].used = false;

    parse_lines(source, length);
    if (g_rt.num_lines == 0) {
        return true;
    }
    exec_block(0, g_rt.num_lines, 0);
    return !g_rt.has_error;
}

} // namespace hudson::services::micropython
