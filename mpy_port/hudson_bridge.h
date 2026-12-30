#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Console / Keyboard IPC bridge
void hudson_mp_write(const char* str, size_t len);
int  hudson_mp_read_char(void);

// VFS bridge (0 = success, -1 = error)
int         hudson_vfs_list(const char* path, char* out_names, size_t max_entries, size_t name_stride);
int         hudson_vfs_getcwd(char* out, size_t out_size);
int         hudson_vfs_chdir(const char* path);
int         hudson_vfs_mkdir(const char* path);
int         hudson_vfs_remove(const char* path);
int         hudson_vfs_exists(const char* path);
int         hudson_vfs_is_dir(const char* path);
const char* hudson_vfs_read(const char* path, size_t* out_len);
int         hudson_vfs_write(const char* path, const char* data, size_t len);

// System info bridge
const char* hudson_sys_fw_name(void);
const char* hudson_sys_fw_display(void);
const char* hudson_sys_fw_reason(void);
const char* hudson_sys_kb_source(void);
int         hudson_sys_usb_ehci_ready(void);
int         hudson_sys_usb_kbd_connected(void);
uint64_t    hudson_sys_ipc_cycles(void);
int         hudson_sys_service_count(void);
int         hudson_sys_service_info(int index, uint32_t* out_pid, const char** out_name, int* out_ok);
const char* hudson_sys_uname(void);

// Entry point called by HudsonOS shell
int hudson_mp_run_source(const char* source, size_t len);

#ifdef __cplusplus
}
#endif
