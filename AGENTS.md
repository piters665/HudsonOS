# HudsonOS — Technical Guide for Future AI Agents

This document describes the complete architecture, microkernel IPC contracts, USB 2.0 EHCI driver, VFS, `hrc` init system, `ed` editor, shell commands, and verification workflow of **HudsonOS**.

## Core Architecture

1. **Architecture**: `x86_64` (64-bit Long Mode), built into a single dual-boot ISO (`build/hudson.iso`, ~1.5 MiB) via `tools/mkiso.py` (pure Python 3).
2. **Custom Bootloaders**:
   - BIOS (`boot/bios/cdboot.asm`): El Torito No-Emulation, embeds `kernel.bin`, switches 16 → 32 → 64-bit Long Mode.
   - UEFI (`boot/uefi/bootx64.asm`): Hand-crafted PE32+ `BOOTX64.EFI`, loads `\KERNEL.BIN` from FAT12 ESP, retrieves GOP framebuffer, calls `ExitBootServices`.
   - `kernel/entry.asm` enables SSE (`CR0.MP`, `CR4.OSFXSR | OSXMMEXCPT`) on both BIOS and UEFI before calling `kernel_main`.
3. **Microkernel Core (`kernel/core/`)**:
   - `boot_detect.*`: Validates `BootInfo` (`magic == 0x48554453`), auto-detects BIOS vs UEFI, binds `EP_DISPLAY` to `vga_srv` or `gop_srv`.
   - `ipc.*`: 64-byte cache-line `Message` (`alignas(64)`), O(1) synchronous `ipc::call()`, lock-free SPSC ring buffer (`send_async`/`recv_async`), `RDTSC` benchmark.
   - `microkernel.*`: Registers `EP_SERIAL`, `EP_DISPLAY`, `EP_BENCH`, `EP_KEYBOARD` and invokes `services::init_srv::run`.

---

## Filesystem (`kernel/vfs.*`) & `hrc` (`services/hrc.*`)

- In-memory VFS (`MAX_NODES = 64`, `MAX_FILE_SIZE = 4096`) seeded at boot with:
  - `/core/` (system space, case-insensitive `core`/`Core` matching):
    - `/core/hrc.conf`: service definitions in `<name> = <pid>` format (`serial_srv`, `display_srv`, `keyboard_srv`, `usb_srv`, `vfs_srv`, `shell_srv`).
    - `/core/sys.inf`: system metadata.
  - `/usr/` (user space, initial CWD):
    - `/usr/readme.txt`.
- `hrc::boot_and_verify()` parses `/core/hrc.conf` strictly at boot (and via the `hrc` command):
  - Prints `(pid <N>) <name> [OK]` (green) or `[FAIL]` (red).
  - If `/core/hrc.conf` is missing, empty, has a syntax error, or names an unknown service, `hrc` prints `[FAIL]` and **halts the CPU** (`cli; hlt`).

---

## USB 2.0 EHCI & Keyboard Input (`kernel/pci.*`, `kernel/usb_ehci.*`, `kernel/keyboard.*`)

- `pci::find_ehci()` scans PCI buses `0..7` for `Class=0x0C, Subclass=0x03, ProgIF=0x20`, enables Bus Master + Memory Space, and maps `BAR0`.
- `usb::init()` performs BIOS-to-OS `EECP` legacy handoff, resets EHCI (`HCRESET`), configures `CONFIGFLAG = 1` + 4 KiB-aligned 1024-entry `PeriodicList`, powers/resets root ports, enumerates USB devices (including 1-level USB hubs), detects **HID Boot Keyboard** (`Class=3, Sub=1, Proto=1`), sets `SET_PROTOCOL(0)`, and arms an 8-byte Interrupt IN `qTD`.
- `keyboard::poll_key()` polls non-blockingly in order:
  1. USB 2.0 EHCI HID (`usb::poll_key`)
  2. PS/2 i8042 (`0x64`/`0x60`, ignoring mouse `status & 0x20`)
  3. COM1 serial (`0x3F8`, including ANSI `ESC [ A/B/C/D` arrows)
- Tracks `last_source()` (`PS2`, `USB`, `Serial`) for the `kbi` command.

---

## Shell (`services/shell.*`) & Editor (`services/editor.*`)

- Startup `Hello World!` banner is removed; boot shows only `hrc` `[OK]` lines followed by `/usr > `.
- Commands (Linux-style + HudsonOS diagnostics): `help`, `clear`, `ls`, `cd`, `pwd`, `mkdir`, `touch`, `rm`, `cat`, `nano`, `python run <file>`, `ps`, `hrc`, `fwinfo`, `kbinfo`, `ipcinfo`, `uname`, `reboot`, `halt`.
- **Real Upstream MicroPython** (`third_party/micropython/` + `mpy_port/` → `build/mpy/libmpy.a`):
  - Uses official MicroPython C core (`py/`), native x86_64 NLR (`MICROPY_NLR_X64=1` for `try`/`except`/`finally` with no libc `setjmp`), IEEE-754 double `float` (`mpy_port/libc_stubs.c`), `mpz` bigints, GC (512 KiB static heap), and `--gc-sections` linking (`kernel.bin` ~180 KiB).
  - Exposes built-in `os` and `hudson` modules (`mpy_port/modhudson.c`, registered via `SRC_QSTR += modhudson.c` in `mpy_port/Makefile` + `mpy_port/qstrdefsport.h`), bridged to C++ IPC/VFS in `services/micropython.cpp`.
  - `PAGE_TABLE_BASE` is placed at `0x80000` in both `boot/bios/cdboot.asm` and `boot/uefi/bootx64.asm` so `0x7C00..0x7FFFF` (~481 KiB) stays free for `cdboot.bin`.
- **Editor `nano`** (`services/editor.cpp`):
  - Flicker-free in-place rendering (no `vga::clear`/`fb::clear` on redraw; redraws only when `dirty == true`).
  - Supports vertical & horizontal scrolling (`MAX_LINES=128`, `MAX_COLS=256`).
- **USB 2.0 EHCI Keyboard Repeat** (`kernel/usb_ehci.cpp`):
  - Implements software typematic repeat (`RDTSC`-based initial delay ~400 ms, repeat interval ~35 ms) so holding keys works on USB HID keyboards as well as PS/2.
- `kernel/core/mem.cpp` provides freestanding `memcpy`, `memset`, `memmove`, `memcmp`.
- `nano <file>` renders a full-screen editor on both BIOS VGA (80×25) and UEFI GOP framebuffer, supporting Arrow keys, `Enter`, `Backspace`, `^S` (`0x13` save to VFS), and `^X` (`0x18` exit).
- `kernel/vga.cpp` tracks `g_fg`/`g_bg` (preserving `Color::Blue` on scroll) and updates the hardware VGA cursor (`0x3D4`/`0x3D5` regs `0x0E`/`0x0F`).

---

## Build & Headless Verification

```bash
cd /home/piotr/vscode/HudsonOS
make clean && make
```

Test BIOS + UEFI Q35 + USB 2.0 EHCI (`usb-kbd`) via QEMU monitor sockets:
- BIOS: `qemu-system-x86_64 -cdrom build/hudson.iso -device usb-ehci,id=ehci -device usb-kbd ...`
- UEFI Q35: `qemu-system-x86_64 -M q35 -drive if=pflash,...,OVMF_CODE.fd ... -device ich9-usb-ehci1,id=ehci -device usb-kbd ...`
- Note: `tools/mkiso.py` calls `args.output.unlink(missing_ok=True)` before writing `build/hudson.iso` so `make` succeeds even if libvirt/virt-manager changed file ownership.
