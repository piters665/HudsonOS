# HudsonOS — Technical Guide for Future AI Agents

This document describes the complete architecture, binary contracts, build pipeline, and verification workflow of **HudsonOS** so future AI agents can safely inspect, debug, and extend the operating system without guessing.

## Core Design Goals

1. **Architecture**: `x86_64` (64-bit Long Mode).
2. **Languages**: C++20 (freestanding) + NASM assembly.
3. **Dual Boot**: A **single ISO 9660 + El Torito image** (`build/hudson.iso`, ~1.5 MiB) boots cleanly as a CD-ROM on both **Legacy BIOS (SeaBIOS)** and **UEFI (OVMF)**.
4. **Custom Bootloaders Only**: No GRUB, Limine, gnu-efi, or mingw-w64.
   - BIOS: hand-written `boot/bios/cdboot.asm` (El Torito No-Emulation, 16 → 32 → 64-bit Long Mode, embeds `kernel.bin`).
   - UEFI: hand-crafted PE32+ x86_64 EFI application (`boot/uefi/bootx64.asm`) assembled directly with `nasm -f bin`.
5. **Zero External ISO Tools**: `tools/mkiso.py` uses only the Python 3 standard library to construct the ISO 9660 filesystem, El Torito Boot Catalog (BIOS + UEFI `0xEF` section), and a 1.44 MiB FAT12 EFI System Partition image.

---

## ISO 9660 + El Torito Layout (`build/hudson.iso`)

Logical block size: **2048 bytes**.

| ISO Sector (LBA) | Contents |
|---|---|
| `0..15` | System Area (32 KiB, zeroes). |
| `16` | Primary Volume Descriptor (`CD001`, type `1`). |
| `17` | El Torito Boot Record Volume Descriptor (points to Boot Catalog at sector `19`). |
| `18` | Volume Descriptor Set Terminator (type `255`). |
| `19` | El Torito Boot Catalog:<br>• Offset `0`: Validation Entry (`Platform = 0x00`, checksum `0 mod 65536`, `0x55 0xAA`).<br>• Offset `32`: Initial/Default Entry — **BIOS No Emulation** (`0x88`, load segment `0x0000` → `0x7C00`, `bios_rba = 23`).<br>• Offset `64`: Final Section Header — **UEFI** (`0x91`, `Platform = 0xEF`, 1 entry).<br>• Offset `96`: Section Entry — **UEFI No Emulation** (`0x88`, `sector_count = 2880` 512-byte sectors, `uefi_rba = 28`). |
| `20` | Root Directory (minimal `.` and `..`). |
| `21` | Little-endian Path Table (L-table). |
| `22` | Big-endian Path Table (M-table). |
| `23..27` | BIOS El Torito boot image (`cdboot.bin`, embeds `kernel.bin`, padded to 2048 B). |
| `28..747` | 1.44 MiB FAT12 EFI System Partition (`esp.img`, 2880 × 512 B sectors) containing `/EFI/BOOT/BOOTX64.EFI` and `/KERNEL.BIN`. |

---

## Memory Map (at Kernel Entry)

Both bootloaders establish the exact same physical/virtual memory layout before jumping to `0x100000`:

| Physical Address | Size | Purpose |
|---|---|---|
| `0x00007C00` | `len(cdboot.bin)` | BIOS El Torito load address (initial real-mode stack grows down from `0x7C00`). |
| `0x00020000` | 24 KiB | 4-level page tables identity-mapping `0x00000000..0xFFFFFFFF` (4 GiB) using 2 MiB huge pages (`0x83 = P | RW | PS`): `PML4` (`0x20000`), `PDPT` (`0x21000`), `PD0..PD3` (`0x22000..0x25000`). |
| `0x00090000` | grows down | Bootloader 32/64-bit stack top before kernel switches to its own `.bss` stack. |
| `0x000B8000` | 4 KiB | VGA text buffer (80×25, BIOS boot only). |
| `0x00100000` | ~8 KiB+ | `kernel.bin` (`_start` placed at exact address `0x100000` by `kernel/linker.ld`). |

> **Caveat (UEFI GOP > 4 GiB)**: The 4 GiB identity map covers standard QEMU GOP framebuffer addresses (`0x80000000`, `0xC0000000`, `0xFD000000`). If a future platform places `FrameBufferBase >= 0x100000000`, extend the page tables in `boot/uefi/bootx64.asm`.

---

## BootInfo ABI Contract (`kernel/boot_info.hpp`)

Both bootloaders pass a pointer to a 48-byte `BootInfo` struct in `RDI` (System V AMD64 ABI first argument):

| Offset | Size | Type | Field | Notes |
|---|---|---|---|---|
| `0` | 4 | `uint32_t` | `magic` | Must be `0x48554453` (`'HUDS'`). |
| `4` | 4 | `uint32_t` | `boot_mode` | `1` = `BIOS`, `2` = `UEFI`. |
| `8` | 4 | `uint32_t` | `reserved` | `0`. |
| `12` | 4 | `uint32_t` | `pad` | Explicit padding (`0`) for 8-byte alignment. |
| `16` | 8 | `uint64_t` | `vga_text_base` | `0xB8000` on BIOS, `0` on UEFI. |
| `24` | 8 | `uint64_t` | `framebuffer.address` | GOP linear framebuffer base (`0` on BIOS or if GOP missing). |
| `32` | 4 | `uint32_t` | `framebuffer.width` | Horizontal resolution in pixels. |
| `36` | 4 | `uint32_t` | `framebuffer.height` | Vertical resolution in pixels. |
| `40` | 4 | `uint32_t` | `framebuffer.pitch` | Bytes per scanline (`PixelsPerScanLine * 4`). |
| `44` | 1 | `uint8_t` | `framebuffer.bpp` | Bits per pixel (`32`). |
| `45` | 1 | `uint8_t` | `framebuffer.red_shift` | `0` for RGB, `16` for BGR. |
| `46` | 1 | `uint8_t` | `framebuffer.green_shift` | `8`. |
| `47` | 1 | `uint8_t` | `framebuffer.blue_shift` | `16` for RGB, `0` for BGR. |

`kernel/boot_info.hpp` enforces these exact sizes and offsets with `static_assert`. **If you edit `BootInfo`, update `boot/bios/cdboot.asm`, `boot/uefi/bootx64.asm`, and `kernel/boot_info.hpp` together.**

---

## Boot Flows

### 1. Legacy BIOS (`boot/bios/cdboot.asm`)
1. SeaBIOS reads the El Torito Initial/Default Entry and loads the entire `cdboot.bin` (which embeds `kernel.bin` via `incbin`) at `0x7C00`. No `INT 13h` disk reads are needed.
2. Normalizes `CS:IP` to `0x0000:0x7C00`, sets VGA text mode 3 (`INT 10h, AX=0x0003`), enables Fast A20 (port `0x92`).
3. Switches to 32-bit Protected Mode and copies `kernel_payload` to `0x100000`.
4. Builds the 4 GiB identity-mapped page tables at `0x20000`, enables `CR4.PAE`, sets `IA32_EFER.LME`, enables `CR0.PG`, loads 64-bit GDT, and far-jumps to 64-bit Long Mode.
5. Populates `BootInfo` (`boot_mode = 1`, `vga_text_base = 0xB8000`), sets `RDI = &boot_info`, and jumps to `0x100000`.

### 2. UEFI (`boot/uefi/bootx64.asm`)
1. OVMF reads the El Torito `0xEF` section entry, mounts the 1.44 MiB FAT12 ESP image via `EFI_SIMPLE_FILE_SYSTEM_PROTOCOL`, and loads `\EFI\BOOT\BOOTX64.EFI`.
2. `BOOTX64.EFI` is a single-section RWX PE32+ image (`Machine=0x8664`, `Subsystem=10`, `FileAlignment=0x200`, `SectionAlignment=0x1000`, `ImageBase=0x400000`, `EntryPoint=RVA 0x1000`). All internal references use RIP-relative addressing (`DEFAULT REL`).
3. Using the **Microsoft x64 ABI**:
   - Clears screen and prints banner via `ST->ConOut`.
   - Locates `EFI_GRAPHICS_OUTPUT_PROTOCOL` (GOP) for framebuffer metadata.
   - Opens `\KERNEL.BIN` from the FAT12 ESP via `LoadedImage` → `SimpleFileSystem`, reads it into a 512 KiB `EfiLoaderData` pool buffer, closes file handles.
   - Runs `GetMemoryMap` + `ExitBootServices` retry loop.
4. Disables interrupts, copies kernel to `0x100000`, switches `RSP` to `0x90000`, builds 4 GiB identity-mapped page tables at `0x20000`, reloads `CR3` and 64-bit GDT, fills `BootInfo` (`boot_mode = 2`, GOP fields), and far-returns (`push 0x08; push 0x100000; retfq`) to `_start`.

### 3. Kernel Entry & Execution (`kernel/`)
- `kernel/entry.asm` (`_start`) clears interrupts and DF, saves `RDI` in `R12`, zeroes `.bss`, switches `RSP` to a 16-byte-aligned 64 KiB stack in `.bss`, restores `RDI`, and calls `kernel_main(const BootInfo* info)`.
- `kernel/kernel.cpp` initializes COM1 (`0x3F8`, 38400 8N1) and prints `Hello World!` plus the detected boot mode to serial.
  - On UEFI (`framebuffer.address != 0`): renders `Hello World!` and metadata onto the GOP linear framebuffer using the built-in 8×8 bitmap font (`kernel/font8x16.hpp`).
  - On BIOS: clears VGA text buffer (`0xB8000`) to blue and writes `Hello World!` and metadata.
- Ends in an infinite `cli; hlt` loop.

---

## Compiler & Linker Flags

```makefile
CXXFLAGS := -std=c++20 -ffreestanding -fno-exceptions -fno-rtti \
            -fno-stack-protector -fno-pic -fno-pie -mno-red-zone \
            -mcmodel=small -O2 -Wall -Wextra -Werror
```

Key notes:
- Use `-mcmodel=small` (NOT `-mcmodel=kernel`), because the kernel is linked at low identity-mapped address `0x100000`.
- Keep `-mno-red-zone` enabled for interrupt safety.
- `kernel/entry.asm` includes `section .note.GNU-stack noalloc noexec nowrite progbits` to avoid binutils warnings.

---

## Building & Headless Testing in QEMU

Build (must succeed with zero warnings):
```bash
cd /home/piotr/vscode/HudsonOS
make clean && make
```

Headless BIOS + UEFI CD-ROM smoke test (safe with `host-spawn` QEMU wrappers):
```bash
DIR=/home/piotr/vscode/HudsonOS/build
cp /run/host/root/usr/share/OVMF/OVMF_VARS.fd "$DIR/_test_OVMF_VARS.fd" 2>/dev/null \
  || cp /usr/share/OVMF/OVMF_VARS.fd "$DIR/_test_OVMF_VARS.fd"

qemu-system-x86_64 -cdrom "$DIR/hudson.iso" \
  -display none -serial file:"$DIR/_bios.log" -monitor none -no-reboot \
  -daemonize -pidfile "$DIR/_bios.pid" < /dev/null

qemu-system-x86_64 \
  -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE.fd \
  -drive if=pflash,format=raw,file="$DIR/_test_OVMF_VARS.fd" \
  -cdrom "$DIR/hudson.iso" \
  -display none -serial file:"$DIR/_uefi.log" -monitor none -no-reboot \
  -daemonize -pidfile "$DIR/_uefi.pid" < /dev/null

sleep 8
kill $(cat "$DIR/_bios.pid") $(cat "$DIR/_uefi.pid") 2>/dev/null || true
cat "$DIR/_bios.log"
cat "$DIR/_uefi.log"
rm -f "$DIR/_test_OVMF_VARS.fd" "$DIR/_bios."* "$DIR/_uefi."*
```

Expected serial output:
- BIOS: `Hello World!` and `HudsonOS x86_64 Kernel - Boot mode: BIOS`.
- UEFI: `HudsonOS UEFI Bootloader`, `GOP framebuffer ready.`, `Kernel loaded, jumping to x86_64 kernel...`, `Hello World!`, and `HudsonOS x86_64 Kernel - Boot mode: UEFI`.

---

## Safe Extension Checklist

1. **Before enabling interrupts (`sti`)**: install a proper 64-bit GDT/TSS and IDT inside the kernel.
2. **If `kernel.bin` grows past ~450 KiB**: El Torito BIOS load at `0x7C00` approaches `0x80000`–`0x9FFFF`; switch to a two-stage loader or move the staging buffer.
3. **If `BOOTX64.EFI` + `kernel.bin` exceed 1.44 MiB**: enlarge `esp.img` in `tools/mkiso.py` (FAT12 max ~2 MiB or switch to FAT16/FAT32) and update `KERNEL_MAX_SIZE` in `boot/uefi/bootx64.asm`.
4. **If adding global C++ constructors**: emit `.init_array` symbols in `kernel/linker.ld` and call them before `kernel_main`.
