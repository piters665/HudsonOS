#include <stdint.h>
#include <stddef.h>

#include "py/compile.h"
#include "py/runtime.h"
#include "py/gc.h"
#include "py/stackctrl.h"
#include "py/lexer.h"
#include "py/builtin.h"
#include "py/mperrno.h"
#include "hudson_bridge.h"

static char g_mpy_heap[MICROPY_HEAP_SIZE];

static void do_str(const char* src, size_t len) {
    nlr_buf_t nlr;
    if (nlr_push(&nlr) == 0) {
        mp_lexer_t* lex = mp_lexer_new_from_str_len(MP_QSTR__lt_stdin_gt_, src, len, 0);
        mp_parse_tree_t parse_tree = mp_parse(lex, MP_PARSE_FILE_INPUT);
        mp_obj_t module_fun = mp_compile(&parse_tree, lex->source_name, false);
        mp_call_function_0(module_fun);
        nlr_pop();
    } else {
        mp_obj_print_exception(&mp_plat_print, (mp_obj_t)nlr.ret_val);
    }
}

int hudson_mp_run_source(const char* source, size_t len) {
    mp_stack_ctrl_init();
    mp_stack_set_limit(32768);
    gc_init(g_mpy_heap, g_mpy_heap + sizeof(g_mpy_heap));
    mp_init();
    do_str(source, len);
    mp_deinit();
    return 0;
}

void gc_collect(void) {
    uint64_t regs[6];
    __asm__ volatile(
        "mov %%rbx, 0(%0)\n\t"
        "mov %%rbp, 8(%0)\n\t"
        "mov %%r12, 16(%0)\n\t"
        "mov %%r13, 24(%0)\n\t"
        "mov %%r14, 32(%0)\n\t"
        "mov %%r15, 40(%0)\n\t"
        :
        : "r"(regs)
        : "memory"
    );
    gc_collect_start();
    void** sp = (void**)&regs[0];
    void** stack_top = (void**)MP_STATE_THREAD(stack_top);
    if (stack_top > sp) {
        gc_collect_root(sp, (size_t)(stack_top - sp));
    }
    gc_collect_end();
}

int readline(vstr_t* line, const char* prompt) {
    if (prompt != NULL) {
        hudson_mp_write(prompt, strlen(prompt));
    }
    for (;;) {
        int ch = hudson_mp_read_char();
        if (ch == '\r' || ch == '\n') {
            return 0;
        }
        if (ch == '\b' || ch == 0x7F) {
            if (line->len > 0) {
                line->len--;
                hudson_mp_write("\b", 1);
            }
        } else if (ch >= ' ' && ch <= '~') {
            vstr_add_byte(line, (byte)ch);
            char c = (char)ch;
            hudson_mp_write(&c, 1);
        }
    }
}

mp_lexer_t* mp_lexer_new_from_file(qstr filename) {
    const char* path = qstr_str(filename);
    size_t len = 0;
    const char* data = hudson_vfs_read(path, &len);
    if (data == NULL) {
        mp_raise_OSError(MP_ENOENT);
    }
    return mp_lexer_new_from_str_len(filename, data, len, 0);
}

mp_import_stat_t mp_import_stat(const char* path) {
    if (!hudson_vfs_exists(path)) {
        return MP_IMPORT_STAT_NO_EXIST;
    }
    if (hudson_vfs_is_dir(path)) {
        return MP_IMPORT_STAT_DIR;
    }
    return MP_IMPORT_STAT_FILE;
}

void nlr_jump_fail(void* val) {
    (void)val;
    hudson_mp_write("MicroPython FATAL: uncaught NLR exception\n", 42);
    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}
