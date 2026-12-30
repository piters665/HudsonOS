#include "py/obj.h"
#include "py/runtime.h"
#include "py/objstr.h"
#include "hudson_bridge.h"

// ============================================================================
// Built-in `os` module connected to HudsonOS VFS
// ============================================================================
static mp_obj_t os_listdir(size_t n_args, const mp_obj_t* args) {
    const char* path = (n_args >= 1) ? mp_obj_str_get_str(args[0]) : "";
    char names[64][32];
    int count = hudson_vfs_list(path, &names[0][0], 64, 32);
    if (count < 0) {
        mp_raise_OSError(2);
    }
    mp_obj_t list = mp_obj_new_list(0, NULL);
    for (int i = 0; i < count; ++i) {
        mp_obj_list_append(list, mp_obj_new_str(names[i], strlen(names[i])));
    }
    return list;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(os_listdir_obj, 0, 1, os_listdir);

static mp_obj_t os_getcwd(void) {
    char buf[128];
    hudson_vfs_getcwd(buf, sizeof(buf));
    return mp_obj_new_str(buf, strlen(buf));
}
static MP_DEFINE_CONST_FUN_OBJ_0(os_getcwd_obj, os_getcwd);

static mp_obj_t os_chdir(mp_obj_t path_obj) {
    const char* path = mp_obj_str_get_str(path_obj);
    if (hudson_vfs_chdir(path) != 0) {
        mp_raise_OSError(2);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(os_chdir_obj, os_chdir);

static mp_obj_t os_mkdir(mp_obj_t path_obj) {
    const char* path = mp_obj_str_get_str(path_obj);
    if (hudson_vfs_mkdir(path) != 0) {
        mp_raise_OSError(17);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(os_mkdir_obj, os_mkdir);

static mp_obj_t os_remove(mp_obj_t path_obj) {
    const char* path = mp_obj_str_get_str(path_obj);
    if (hudson_vfs_remove(path) != 0) {
        mp_raise_OSError(2);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(os_remove_obj, os_remove);

static mp_obj_t os_exists(mp_obj_t path_obj) {
    return mp_obj_new_bool(hudson_vfs_exists(mp_obj_str_get_str(path_obj)) != 0);
}
static MP_DEFINE_CONST_FUN_OBJ_1(os_exists_obj, os_exists);

static mp_obj_t os_read(mp_obj_t path_obj) {
    size_t len = 0;
    const char* data = hudson_vfs_read(mp_obj_str_get_str(path_obj), &len);
    if (data == NULL) {
        mp_raise_OSError(2);
    }
    return mp_obj_new_str(data, len);
}
static MP_DEFINE_CONST_FUN_OBJ_1(os_read_obj, os_read);

static mp_obj_t os_write(mp_obj_t path_obj, mp_obj_t data_obj) {
    size_t len = 0;
    const char* data = mp_obj_str_get_data(data_obj, &len);
    if (hudson_vfs_write(mp_obj_str_get_str(path_obj), data, len) != 0) {
        mp_raise_OSError(5);
    }
    return mp_obj_new_int((mp_int_t)len);
}
static MP_DEFINE_CONST_FUN_OBJ_2(os_write_obj, os_write);

static const mp_rom_map_elem_t os_module_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_os) },
    { MP_ROM_QSTR(MP_QSTR_listdir),  MP_ROM_PTR(&os_listdir_obj) },
    { MP_ROM_QSTR(MP_QSTR_getcwd),   MP_ROM_PTR(&os_getcwd_obj) },
    { MP_ROM_QSTR(MP_QSTR_chdir),    MP_ROM_PTR(&os_chdir_obj) },
    { MP_ROM_QSTR(MP_QSTR_mkdir),    MP_ROM_PTR(&os_mkdir_obj) },
    { MP_ROM_QSTR(MP_QSTR_remove),   MP_ROM_PTR(&os_remove_obj) },
    { MP_ROM_QSTR(MP_QSTR_exists),   MP_ROM_PTR(&os_exists_obj) },
    { MP_ROM_QSTR(MP_QSTR_read),     MP_ROM_PTR(&os_read_obj) },
    { MP_ROM_QSTR(MP_QSTR_write),    MP_ROM_PTR(&os_write_obj) },
};
static MP_DEFINE_CONST_DICT(os_module_globals, os_module_globals_table);

const mp_obj_module_t mp_module_os = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t*)&os_module_globals,
};
MP_REGISTER_MODULE(MP_QSTR_os, mp_module_os);

// ============================================================================
// Built-in `hudson` system module
// ============================================================================
static mp_obj_t hudson_fwinfo(void) {
    mp_obj_t dict = mp_obj_new_dict(3);
    const char* fw  = hudson_sys_fw_name();
    const char* dsp = hudson_sys_fw_display();
    const char* rsn = hudson_sys_fw_reason();
    mp_obj_dict_store(dict, MP_OBJ_NEW_QSTR(MP_QSTR_firmware), mp_obj_new_str(fw, strlen(fw)));
    mp_obj_dict_store(dict, MP_OBJ_NEW_QSTR(MP_QSTR_display),  mp_obj_new_str(dsp, strlen(dsp)));
    mp_obj_dict_store(dict, MP_OBJ_NEW_QSTR(MP_QSTR_reason),   mp_obj_new_str(rsn, strlen(rsn)));
    return dict;
}
static MP_DEFINE_CONST_FUN_OBJ_0(hudson_fwinfo_obj, hudson_fwinfo);

static mp_obj_t hudson_kbinfo(void) {
    mp_obj_t dict = mp_obj_new_dict(3);
    const char* src = hudson_sys_kb_source();
    mp_obj_dict_store(dict, MP_OBJ_NEW_QSTR(MP_QSTR_source),   mp_obj_new_str(src, strlen(src)));
    mp_obj_dict_store(dict, MP_OBJ_NEW_QSTR(MP_QSTR_usb_ehci), mp_obj_new_bool(hudson_sys_usb_ehci_ready() != 0));
    mp_obj_dict_store(dict, MP_OBJ_NEW_QSTR(MP_QSTR_usb_kbd),  mp_obj_new_bool(hudson_sys_usb_kbd_connected() != 0));
    return dict;
}
static MP_DEFINE_CONST_FUN_OBJ_0(hudson_kbinfo_obj, hudson_kbinfo);

static mp_obj_t hudson_ipcinfo(void) {
    mp_obj_t dict = mp_obj_new_dict(1);
    mp_obj_dict_store(dict, MP_OBJ_NEW_QSTR(MP_QSTR_cycles_per_call),
                      mp_obj_new_int_from_ull(hudson_sys_ipc_cycles()));
    return dict;
}
static MP_DEFINE_CONST_FUN_OBJ_0(hudson_ipcinfo_obj, hudson_ipcinfo);

static mp_obj_t hudson_services(void) {
    mp_obj_t list = mp_obj_new_list(0, NULL);
    int n = hudson_sys_service_count();
    for (int i = 0; i < n; ++i) {
        uint32_t pid = 0;
        const char* name = "";
        int ok = 0;
        if (hudson_sys_service_info(i, &pid, &name, &ok) == 0) {
            mp_obj_t items[3] = {
                mp_obj_new_int_from_uint(pid),
                mp_obj_new_str(name, strlen(name)),
                mp_obj_new_bool(ok != 0),
            };
            mp_obj_list_append(list, mp_obj_new_tuple(3, items));
        }
    }
    return list;
}
static MP_DEFINE_CONST_FUN_OBJ_0(hudson_services_obj, hudson_services);

static mp_obj_t hudson_uname(void) {
    const char* s = hudson_sys_uname();
    return mp_obj_new_str(s, strlen(s));
}
static MP_DEFINE_CONST_FUN_OBJ_0(hudson_uname_obj, hudson_uname);

static const mp_rom_map_elem_t hudson_module_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_hudson) },
    { MP_ROM_QSTR(MP_QSTR_fwinfo),   MP_ROM_PTR(&hudson_fwinfo_obj) },
    { MP_ROM_QSTR(MP_QSTR_kbinfo),   MP_ROM_PTR(&hudson_kbinfo_obj) },
    { MP_ROM_QSTR(MP_QSTR_ipcinfo),  MP_ROM_PTR(&hudson_ipcinfo_obj) },
    { MP_ROM_QSTR(MP_QSTR_services), MP_ROM_PTR(&hudson_services_obj) },
    { MP_ROM_QSTR(MP_QSTR_uname),    MP_ROM_PTR(&hudson_uname_obj) },
};
static MP_DEFINE_CONST_DICT(hudson_module_globals, hudson_module_globals_table);

const mp_obj_module_t mp_module_hudson = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t*)&hudson_module_globals,
};
MP_REGISTER_MODULE(MP_QSTR_hudson, mp_module_hudson);
