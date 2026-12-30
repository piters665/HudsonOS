; ============================================================================
; HudsonOS - Custom BIOS El Torito CD-ROM Bootloader (No Emulation)
; Architecture: x86 16-bit Real Mode -> 32-bit Protected Mode -> 64-bit Long Mode
;
; Loaded by BIOS/SeaBIOS from El Torito Boot Catalog at 0x07C0:0x0000 (0x7C00).
; Because the entire bootloader + embedded kernel.bin are loaded in one read
; by the CD-ROM firmware, no INT 13h disk reads are required.
;
; Responsibilities:
;   1. Normalize CS:IP to 0x0000:0x7C00, init segments & stack
;   2. Set VGA text mode 3 (80x25, clears screen)
;   3. Enable Fast A20 gate (port 0x92)
;   4. Enter 32-bit Protected Mode, copy embedded kernel.bin to 0x100000
;   5. Set up 4-level paging identity-mapping first 4 GiB (2 MiB huge pages)
;   6. Enter 64-bit Long Mode, fill BootInfo, jump to kernel_main(BootInfo*)
; ============================================================================

BITS 16
ORG 0x7C00

%ifndef KERNEL_BIN
%define KERNEL_BIN "build/kernel.bin"
%endif

KERNEL_LOAD_ADDR    equ 0x00100000  ; 1 MiB final load address
PAGE_TABLE_BASE     equ 0x00080000  ; 24 KiB: PML4, PDPT, PD0..PD3 (leaves 0x7C00..0x7FFFF free for kernel)
STACK_TOP_32        equ 0x00090000
STACK_TOP_64        equ 0x00090000

BOOT_INFO_MAGIC     equ 0x48554453  ; 'HUDS'
BOOT_MODE_BIOS      equ 1
VGA_TEXT_BASE       equ 0x000B8000

start:
    cli
    ; Normalize CS to 0x0000 (some BIOSes jump to 0x07C0:0x0000, others 0x0000:0x7C00)
    jmp 0x0000:.norm
.norm:
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti

    ; Set VGA text mode 3 (80x25 color, clears screen)
    mov ax, 0x0003
    int 0x10

    mov si, msg_boot
    call print_str_16

    ; Enable Fast A20 gate (port 0x92)
    in al, 0x92
    test al, 0x02
    jnz .a20_done
    or al, 0x02
    and al, 0xFE        ; avoid fast reset (bit 0)
    out 0x92, al
.a20_done:

    ; Switch to 32-bit Protected Mode
    cli
    lgdt [gdt32_desc]
    mov eax, cr0
    or eax, 0x1
    mov cr0, eax
    jmp 0x08:pm32_entry

print_str_16:
    lodsb
    test al, al
    jz .ret
    mov ah, 0x0E
    xor bx, bx
    mov bl, 0x07
    int 0x10
    jmp print_str_16
.ret:
    ret

msg_boot: db "HudsonOS BIOS CD Bootloader (El Torito)...", 13, 10, 0

; ----------------------------------------------------------------------------
; 32-bit GDT (flat code/data)
; ----------------------------------------------------------------------------
align 8
gdt32:
    dq 0x0000000000000000   ; null
    dq 0x00CF9A000000FFFF   ; 0x08: 32-bit code (base=0, limit=4GiB, RX)
    dq 0x00CF92000000FFFF   ; 0x10: 32-bit data (base=0, limit=4GiB, RW)
gdt32_end:

gdt32_desc:
    dw gdt32_end - gdt32 - 1
    dd gdt32

; ----------------------------------------------------------------------------
; 64-bit GDT (long mode code/data)
; ----------------------------------------------------------------------------
align 8
gdt64:
    dq 0x0000000000000000   ; null
    dq 0x00AF9A000000FFFF   ; 0x08: 64-bit code (L=1, RX)
    dq 0x00CF92000000FFFF   ; 0x10: 64-bit data (RW)
gdt64_end:

gdt64_desc:
    dw gdt64_end - gdt64 - 1
    dd gdt64

; ----------------------------------------------------------------------------
; 32-bit Protected Mode Entry
; ----------------------------------------------------------------------------
BITS 32
pm32_entry:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, STACK_TOP_32

    ; Copy embedded kernel.bin to 0x100000 (1 MiB)
    mov esi, kernel_payload
    mov edi, KERNEL_LOAD_ADDR
    mov ecx, kernel_payload_end - kernel_payload
    cld
    rep movsb

    ; Zero 24 KiB for page tables: PML4 (4K) + PDPT (4K) + 4 x PD (16K)
    mov edi, PAGE_TABLE_BASE
    xor eax, eax
    mov ecx, (6 * 4096) / 4
    rep stosd

    ; PML4[0] -> PDPT (0x21000 | Present | Writable)
    mov dword [PAGE_TABLE_BASE + 0x0000], (PAGE_TABLE_BASE + 0x1000) | 0x03

    ; PDPT[0..3] -> PD0..PD3 (identity map first 4 GiB)
    mov dword [PAGE_TABLE_BASE + 0x1000 + 0 * 8], (PAGE_TABLE_BASE + 0x2000) | 0x03
    mov dword [PAGE_TABLE_BASE + 0x1000 + 1 * 8], (PAGE_TABLE_BASE + 0x3000) | 0x03
    mov dword [PAGE_TABLE_BASE + 0x1000 + 2 * 8], (PAGE_TABLE_BASE + 0x4000) | 0x03
    mov dword [PAGE_TABLE_BASE + 0x1000 + 3 * 8], (PAGE_TABLE_BASE + 0x5000) | 0x03

    ; Fill PD0..PD3: 2048 entries of 2 MiB huge pages (0x83 = P|RW|PS)
    mov edi, PAGE_TABLE_BASE + 0x2000
    mov eax, 0x00000083
    mov ecx, 2048
.map_loop:
    mov [edi], eax
    mov dword [edi + 4], 0
    add eax, 0x00200000
    add edi, 8
    dec ecx
    jnz .map_loop

    ; Load PML4 into CR3
    mov eax, PAGE_TABLE_BASE
    mov cr3, eax

    ; Enable PAE (CR4 bit 5)
    mov eax, cr4
    or eax, (1 << 5)
    mov cr4, eax

    ; Enable Long Mode in IA32_EFER MSR (0xC0000080, bit 8)
    mov ecx, 0xC0000080
    rdmsr
    or eax, (1 << 8)
    wrmsr

    ; Enable Paging (CR0 bit 31)
    mov eax, cr0
    or eax, (1 << 31)
    mov cr0, eax

    ; Load 64-bit GDT and far jump into 64-bit Long Mode
    lgdt [gdt64_desc]
    jmp 0x08:lm64_entry

; ----------------------------------------------------------------------------
; 64-bit Long Mode Entry
; ----------------------------------------------------------------------------
BITS 64
lm64_entry:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov rsp, STACK_TOP_64

    ; Populate BootInfo struct (matches kernel/boot_info.hpp exactly)
    lea rdi, [rel boot_info]
    mov dword [rdi + 0],  BOOT_INFO_MAGIC
    mov dword [rdi + 4],  BOOT_MODE_BIOS
    mov dword [rdi + 8],  0
    mov dword [rdi + 12], 0
    mov qword [rdi + 16], VGA_TEXT_BASE
    mov qword [rdi + 24], 0     ; framebuffer.address = 0 (BIOS VGA text mode)
    mov dword [rdi + 32], 0
    mov dword [rdi + 36], 0
    mov dword [rdi + 40], 0
    mov dword [rdi + 44], 0

    ; Jump to kernel entry point at 0x100000 with BootInfo* in RDI
    mov rax, KERNEL_LOAD_ADDR
    jmp rax

align 8
boot_info:
    times 48 db 0

; ----------------------------------------------------------------------------
; Embedded kernel.bin payload
; ----------------------------------------------------------------------------
align 16
kernel_payload:
    incbin KERNEL_BIN
kernel_payload_end:

; Pad to 2048-byte ISO CD sector boundary
times ((($ - $$) + 2047) & ~2047) - ($ - $$) db 0
