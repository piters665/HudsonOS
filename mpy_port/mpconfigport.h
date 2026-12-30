#pragma once

#include <stdint.h>
#include <stddef.h>

// Real MicroPython configuration for HudsonOS x86_64 bare-metal microkernel
#define MICROPY_CONFIG_ROM_LEVEL            (MICROPY_CONFIG_ROM_LEVEL_CORE_FEATURES)

// Core compiler & runtime
#define MICROPY_ENABLE_COMPILER             (1)
#define MICROPY_ENABLE_GC                   (1)
#define MICROPY_ENABLE_EXTERNAL_IMPORT      (1)
#define MICROPY_ENABLE_SOURCE_LINE          (1)
#define MICROPY_ERROR_REPORTING             (MICROPY_ERROR_REPORTING_DETAILED)
#define MICROPY_HELPER_REPL                 (0)
#define MICROPY_MODULE_FROZEN_MPY           (0)
#define MICROPY_CPYTHON_COMPAT              (1)

// Full Python data types
#define MICROPY_LONGINT_IMPL                (MICROPY_LONGINT_IMPL_MPZ)
#define MICROPY_FLOAT_IMPL                  (MICROPY_FLOAT_IMPL_DOUBLE)
#define MICROPY_PY_BUILTINS_FLOAT           (1)
#define MICROPY_PY_BUILTINS_COMPLEX         (0)
#define MICROPY_PY_BUILTINS_STR_UNICODE     (0)
#define MICROPY_PY_BUILTINS_INPUT           (1)
#define MICROPY_PY_BUILTINS_HELP            (0)
#define MICROPY_PY_BUILTINS_EVAL_EXEC       (1)
#define MICROPY_PY_BUILTINS_EXECFILE        (0)
#define MICROPY_PY_BUILTINS_PROPERTY        (1)
#define MICROPY_PY_BUILTINS_SET             (1)
#define MICROPY_PY_BUILTINS_SLICE           (1)
#define MICROPY_PY_BUILTINS_ENUMERATE       (1)
#define MICROPY_PY_BUILTINS_FILTER          (1)
#define MICROPY_PY_BUILTINS_MAP             (1)
#define MICROPY_PY_BUILTINS_REVERSED        (1)
#define MICROPY_PY_BUILTINS_MIN_MAX         (1)
#define MICROPY_PY_BUILTINS_ROUND_INT       (1)
#define MICROPY_PY_BUILTINS_POW3            (1)

// Native x86_64 NLR for try/except/finally (no libc setjmp needed!)
#define MICROPY_NLR_SETJMP                  (0)
#define MICROPY_NLR_X64                     (1)

// Standard library modules (lightweight, zero OS deps)
#define MICROPY_PY_MATH                     (0)
#define MICROPY_PY_CMATH                    (0)
#define MICROPY_PY_IO                       (0)
#define MICROPY_PY_STRUCT                   (0)
#define MICROPY_PY_COLLECTIONS              (0)
#define MICROPY_PY_ARRAY                    (0)
#define MICROPY_PY_SYS_MODULES              (1)
#define MICROPY_PY_SYS_EXIT                 (1)
#define MICROPY_PY_SYS_PATH                 (1)
#define MICROPY_PY_SYS_ARGV                 (0)
#define MICROPY_PY_SYS_PLATFORM             "hudsonos"
#define MICROPY_PY_GC                       (1)
#define MICROPY_PY_BUILTINS_BYTEARRAY       (1)

// Paths & allocator
#define MICROPY_ALLOC_PATH_MAX              (128)
#define MICROPY_ALLOC_PARSE_CHUNK_INIT      (16)
#define MICROPY_STACK_CHECK                 (1)

// Platform types (freestanding x86_64)
typedef int64_t mp_off_t;

#ifndef alloca
#define alloca(size) __builtin_alloca(size)
#endif

// Suppress missing libc headers inside py/*.h where not strictly required
#define MICROPY_HW_BOARD_NAME "HudsonOS"
#define MICROPY_HW_MCU_NAME   "x86_64"
#define MICROPY_HEAP_SIZE     (512 * 1024)

// Expose port root state
#define MP_STATE_PORT MP_STATE_VM

// No POSIX/libc stdout or errno
#define MICROPY_MIN_USE_STDOUT (0)
#define MICROPY_USE_INTERNAL_PRINTF (1)

// No read-only/errno quirks
#define MICROPY_PY_OS_DUPTERM (0)
#define MICROPY_ENABLE_FINALISER (0)
