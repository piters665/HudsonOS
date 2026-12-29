; ============================================================================
; HudsonOS - Custom UEFI x86_64 Bootloader (BOOTX64.EFI)
; Format: Hand-crafted PE32+ EFI Application (Subsystem = 10, Machine = 0x8664)
;
; Responsibilities:
;   1. Clear screen and print bootloader banner via ConOut
;   2. Locate EFI_GRAPHICS_OUTPUT_PROTOCOL (GOP) for linear framebuffer info
;   3. Open \KERNEL.BIN from the ESP via LoadedImage -> SimpleFileSystem
;   4. Load \KERNEL.BIN into physical address 0x100000 (1 MiB)
;   5. Call GetMemoryMap and ExitBootServices (with retry loop)
;   6. Disable interrupts, load 64-bit GDT, set up 4 GiB identity map (2 MiB pages)
;   7. Fill BootInfo struct and jump to kernel_main(const BootInfo*) at 0x100000
; ============================================================================

BITS 64
DEFAULT REL

%define KERNEL_LOAD_ADDR    0x00100000
%define KERNEL_MAX_SIZE     0x00080000  ; 512 KiB buffer
%define PAGE_TABLE_BASE     0x00020000  ; 24 KiB: PML4, PDPT, PD0..PD3 (reserved after ExitBootServices)
%define STACK_TOP_64        0x00090000

%define BOOT_INFO_MAGIC     0x48554453  ; 'HUDS'
%define BOOT_MODE_UEFI      2

%define EFI_FILE_MODE_READ  0x0000000000000001
%define EFI_LOADER_DATA     2
%define EFI_ALLOC_ANY       0

%define IMAGE_BASE          0x00400000
%define SECTION_ALIGN       0x1000
%define FILE_ALIGN          0x0200
%define HEADER_SIZE         0x0200
%define CODE_RVA            0x1000

; ============================================================================
; DOS Header (0x00 .. 0x3F)
; ============================================================================
dos_header:
    dw 0x5A4D                       ; 'MZ'
    times 0x3A db 0
    dd pe_header - dos_header       ; e_lfanew = 0x40

; ============================================================================
; PE Signature + COFF File Header (0x40 .. 0x57)
; ============================================================================
pe_header:
    db 'P', 'E', 0, 0
coff_header:
    dw 0x8664                       ; Machine: AMD64 (x86_64)
    dw 1                            ; NumberOfSections
    dd 0                            ; TimeDateStamp
    dd 0                            ; PointerToSymbolTable
    dd 0                            ; NumberOfSymbols
    dw opt_header_end - opt_header  ; SizeOfOptionalHeader (0xF0 = 240)
    dw 0x0206                       ; Characteristics: executable, no line nums, no debug

; ============================================================================
; PE32+ Optional Header (0x58 .. 0x147)
; ============================================================================
opt_header:
    dw 0x020B                       ; Magic: PE32+
    db 0, 0                         ; Linker version
    dd section_raw_size             ; SizeOfCode
    dd 0                            ; SizeOfInitializedData
    dd 0                            ; SizeOfUninitializedData
    dd CODE_RVA                     ; AddressOfEntryPoint
    dd CODE_RVA                     ; BaseOfCode
    dq IMAGE_BASE                   ; ImageBase
    dd SECTION_ALIGN                ; SectionAlignment
    dd FILE_ALIGN                   ; FileAlignment
    dw 0, 0                         ; OS version
    dw 0, 0                         ; Image version
    dw 0, 0                         ; Subsystem version
    dd 0                            ; Win32VersionValue
    dd CODE_RVA + ((section_raw_size + SECTION_ALIGN - 1) & ~(SECTION_ALIGN - 1)) ; SizeOfImage
    dd HEADER_SIZE                  ; SizeOfHeaders
    dd 0                            ; CheckSum
    dw 10                           ; Subsystem: EFI_APPLICATION
    dw 0                            ; DllCharacteristics
    dq 0x100000                     ; SizeOfStackReserve
    dq 0x10000                      ; SizeOfStackCommit
    dq 0x100000                     ; SizeOfHeapReserve
    dq 0x10000                      ; SizeOfHeapCommit
    dd 0                            ; LoaderFlags
    dd 16                           ; NumberOfRvaAndSizes
    times 16 dq 0                   ; Data directories (empty)
opt_header_end:

; ============================================================================
; Section Table (1 unified RWX .text section for RIP-relative simplicity)
; ============================================================================
section_table:
    db ".text", 0, 0, 0             ; Name (8 bytes)
    dd section_raw_size             ; VirtualSize
    dd CODE_RVA                     ; VirtualAddress
    dd section_raw_size             ; SizeOfRawData
    dd HEADER_SIZE                  ; PointerToRawData
    dd 0                            ; PointerToRelocations
    dd 0                            ; PointerToLinenumbers
    dw 0                            ; NumberOfRelocations
    dw 0                            ; NumberOfLinenumbers
    dd 0xE0000060                   ; CODE | INITIALIZED_DATA | MEM_READ | MEM_WRITE | MEM_EXECUTE

; Pad headers to FILE_ALIGN (0x200)
times HEADER_SIZE - ($ - $$) db 0

; ============================================================================
; .text section (file offset 0x200, virtual RVA 0x1000)
; Entry point: efi_main(EFI_HANDLE ImageHandle [RCX], EFI_SYSTEM_TABLE* ST [RDX])
; ============================================================================
section_start:

efi_main:
    push rbp
    mov rbp, rsp
    ; Align stack to 16 bytes + reserve local space & 32-byte shadow space
    and rsp, -16
    sub rsp, 0x60

    mov [image_handle], rcx
    mov [system_table], rdx

    ; Save ConOut and BootServices
    mov rax, [rdx + 0x40]           ; ST->ConOut
    mov [con_out], rax
    mov rax, [rdx + 0x60]           ; ST->BootServices
    mov [boot_services], rax

    ; ConOut->ClearScreen(ConOut)
    mov rcx, [con_out]
    call [rcx + 0x30]

    ; ConOut->OutputString(ConOut, msg_banner)
    mov rcx, [con_out]
    lea rdx, [msg_banner]
    call [rcx + 0x08]

    ; 1. Locate GOP (optional: if unavailable, framebuffer.address stays 0)
    mov rax, [boot_services]
    lea rcx, [guid_gop]
    xor rdx, rdx
    lea r8, [gop_ptr]
    call [rax + 0x140]              ; BS->LocateProtocol
    test rax, rax
    jnz .no_gop

    mov rax, [gop_ptr]
    mov rbx, [rax + 0x18]           ; GOP->Mode
    mov rcx, [rbx + 0x18]           ; Mode->FrameBufferBase
    mov [fb_addr], rcx
    mov rdx, [rbx + 0x08]           ; Mode->Info
    mov ecx, [rdx + 0x04]           ; HorizontalResolution
    mov [fb_width], ecx
    mov ecx, [rdx + 0x08]           ; VerticalResolution
    mov [fb_height], ecx
    mov ecx, [rdx + 0x20]           ; PixelsPerScanLine
    shl ecx, 2                      ; pitch = pixels * 4 (32 bpp)
    mov [fb_pitch], ecx
    mov ecx, [rdx + 0x0C]           ; PixelFormat
    cmp ecx, 0                      ; PixelRedGreenBlueReserved8BitPerColor
    je .gop_rgb
    ; Default / BGR (PixelBlueGreenRedReserved8BitPerColor = 1)
    mov byte [fb_r_shift], 16
    mov byte [fb_g_shift], 8
    mov byte [fb_b_shift], 0
    jmp .gop_done
.gop_rgb:
    mov byte [fb_r_shift], 0
    mov byte [fb_g_shift], 8
    mov byte [fb_b_shift], 16
.gop_done:
    mov rcx, [con_out]
    lea rdx, [msg_gop_ok]
    call [rcx + 0x08]
.no_gop:

    ; 2. HandleProtocol(ImageHandle, LoadedImageGUID, &loaded_image)
    mov rax, [boot_services]
    mov rcx, [image_handle]
    lea rdx, [guid_loaded_image]
    lea r8, [loaded_image]
    call [rax + 0x98]               ; BS->HandleProtocol
    test rax, rax
    jnz fail_loaded_image

    ; 3. HandleProtocol(loaded_image->DeviceHandle, SimpleFSGUID, &fs_proto)
    mov rax, [boot_services]
    mov rcx, [loaded_image]
    mov rcx, [rcx + 0x18]           ; DeviceHandle
    lea rdx, [guid_simple_fs]
    lea r8, [fs_proto]
    call [rax + 0x98]               ; BS->HandleProtocol
    test rax, rax
    jnz fail_fs

    ; 4. fs_proto->OpenVolume(fs_proto, &root_dir)
    mov rcx, [fs_proto]
    lea rdx, [root_dir]
    call [rcx + 0x08]               ; OpenVolume
    test rax, rax
    jnz fail_fs

    ; 5. root_dir->Open(root_dir, &kernel_file, L"\\KERNEL.BIN", READ, 0)
    mov rcx, [root_dir]
    lea rdx, [kernel_file]
    lea r8, [kernel_path]
    mov r9, EFI_FILE_MODE_READ
    mov qword [rsp + 0x20], 0       ; Attributes (5th argument)
    call [rcx + 0x08]               ; Open
    test rax, rax
    jnz fail_open

    ; 6. Allocate staging buffer via AllocatePool(EfiLoaderData, KERNEL_MAX_SIZE, &kernel_buf)
    mov rax, [boot_services]
    mov rcx, EFI_LOADER_DATA
    mov rdx, KERNEL_MAX_SIZE
    lea r8, [kernel_buf]
    call [rax + 0x40]               ; BS->AllocatePool
    test rax, rax
    jnz fail_read

    ; 7. kernel_file->Read(kernel_file, &kernel_size, kernel_buf)
    mov qword [kernel_size], KERNEL_MAX_SIZE
    mov rcx, [kernel_file]
    lea rdx, [kernel_size]
    mov r8, [kernel_buf]
    call [rcx + 0x20]               ; Read
    test rax, rax
    jnz fail_read

    ; Close kernel_file and root_dir
    mov rcx, [kernel_file]
    call [rcx + 0x10]               ; Close
    mov rcx, [root_dir]
    call [rcx + 0x10]               ; Close

    ; Print success message before ExitBootServices
    mov rcx, [con_out]
    lea rdx, [msg_loaded]
    call [rcx + 0x08]

    ; 8. Allocate buffer for MemoryMap (16 KiB)
    mov rax, [boot_services]
    mov rcx, EFI_LOADER_DATA
    mov rdx, 0x4000
    lea r8, [mmap_buf]
    call [rax + 0x40]               ; BS->AllocatePool
    test rax, rax
    jnz fail_mmap

    ; 9. GetMemoryMap + ExitBootServices (retry loop for changing MapKey)
.exit_retry:
    mov qword [mmap_size], 0x4000
    mov rax, [boot_services]
    lea rcx, [mmap_size]
    mov rdx, [mmap_buf]
    lea r8, [map_key]
    lea r9, [desc_size]
    lea r10, [desc_ver]
    mov [rsp + 0x20], r10
    call [rax + 0x38]               ; BS->GetMemoryMap
    test rax, rax
    jnz fail_mmap

    mov rax, [boot_services]
    mov rcx, [image_handle]
    mov rdx, [map_key]
    call [rax + 0xE8]               ; BS->ExitBootServices
    test rax, rax
    jnz .exit_retry

    ; ========================================================================
    ; We now own the machine! Boot Services are gone.
    ; ========================================================================
    cli

    ; Copy kernel from staging buffer to 0x100000 (1 MiB)
    mov rsi, [kernel_buf]
    mov rdi, KERNEL_LOAD_ADDR
    mov rcx, [kernel_size]
    cld
    rep movsb

    ; Switch to our own stack in low memory
    mov rsp, STACK_TOP_64

    ; Build 4 GiB identity-mapped page tables at PAGE_TABLE_BASE (24 KiB)
    ; (Also covers GOP linear framebuffer when < 4 GiB, which is standard in QEMU/OVMF)
    mov rdi, PAGE_TABLE_BASE
    xor rax, rax
    mov rcx, (6 * 4096) / 8
    rep stosq

    ; PML4[0] -> PDPT
    mov rbx, PAGE_TABLE_BASE
    mov qword [rbx + 0x0000], (PAGE_TABLE_BASE + 0x1000) | 0x03

    ; PDPT[0..3] -> PD0..PD3
    mov qword [rbx + 0x1000 + 0 * 8], (PAGE_TABLE_BASE + 0x2000) | 0x03
    mov qword [rbx + 0x1000 + 1 * 8], (PAGE_TABLE_BASE + 0x3000) | 0x03
    mov qword [rbx + 0x1000 + 2 * 8], (PAGE_TABLE_BASE + 0x4000) | 0x03
    mov qword [rbx + 0x1000 + 3 * 8], (PAGE_TABLE_BASE + 0x5000) | 0x03

    ; Fill PD0..PD3 with 2048 x 2 MiB huge pages (P | RW | PS = 0x83)
    mov rdi, PAGE_TABLE_BASE + 0x2000
    xor rax, rax
    or rax, 0x83
    mov rcx, 2048
.map_loop:
    mov [rdi], rax
    add rax, 0x200000
    add rdi, 8
    dec rcx
    jnz .map_loop

    ; Load our 64-bit GDT (and keep RIP-relative base working cleanly)
    lea rax, [gdt64]
    mov [gdt64_desc + 2], rax
    lgdt [gdt64_desc]

    ; Reload CR3 with our identity-mapped page tables
    mov rax, PAGE_TABLE_BASE
    mov cr3, rax

    ; Populate BootInfo struct (matches kernel/boot_info.hpp exactly)
    lea rdi, [boot_info]
    mov dword [rdi + 0],  BOOT_INFO_MAGIC
    mov dword [rdi + 4],  BOOT_MODE_UEFI
    mov dword [rdi + 8],  0
    mov dword [rdi + 12], 0
    mov qword [rdi + 16], 0         ; vga_text_base = 0 (UEFI uses GOP framebuffer)
    mov rax, [fb_addr]
    mov qword [rdi + 24], rax
    mov eax, [fb_width]
    mov dword [rdi + 32], eax
    mov eax, [fb_height]
    mov dword [rdi + 36], eax
    mov eax, [fb_pitch]
    mov dword [rdi + 40], eax
    mov byte  [rdi + 44], 32        ; bpp
    mov al, [fb_r_shift]
    mov byte  [rdi + 45], al
    mov al, [fb_g_shift]
    mov byte  [rdi + 46], al
    mov al, [fb_b_shift]
    mov byte  [rdi + 47], al

    ; Jump to kernel_main(const BootInfo*) at 0x100000 with BootInfo* in RDI
    ; Note: Do a far return to reload CS with our 64-bit code selector 0x08
    push qword 0x08
    push qword KERNEL_LOAD_ADDR
    retfq

; ----------------------------------------------------------------------------
; Error handlers (print message via ConOut and halt)
; ----------------------------------------------------------------------------
fail_loaded_image:
    lea rdx, [msg_err_li]
    jmp fail_common
fail_fs:
    lea rdx, [msg_err_fs]
    jmp fail_common
fail_open:
    lea rdx, [msg_err_open]
    jmp fail_common
fail_read:
    lea rdx, [msg_err_read]
    jmp fail_common
fail_mmap:
    lea rdx, [msg_err_mmap]
fail_common:
    mov rcx, [con_out]
    call [rcx + 0x08]
.halt:
    cli
    hlt
    jmp .halt

; ============================================================================
; Data (inside same unified section for clean RIP-relative access)
; ============================================================================
align 8
gdt64:
    dq 0x0000000000000000           ; null
    dq 0x00AF9A000000FFFF           ; 0x08: 64-bit code (L=1, RX)
    dq 0x00CF92000000FFFF           ; 0x10: 64-bit data (RW)
gdt64_end:

gdt64_desc:
    dw gdt64_end - gdt64 - 1
    dq 0                            ; filled at runtime

align 8
image_handle:   dq 0
system_table:   dq 0
con_out:        dq 0
boot_services:  dq 0
gop_ptr:        dq 0
loaded_image:   dq 0
fs_proto:       dq 0
root_dir:       dq 0
kernel_file:    dq 0
kernel_buf:     dq 0
kernel_size:    dq 0
mmap_buf:       dq 0
mmap_size:      dq 0
map_key:        dq 0
desc_size:      dq 0
desc_ver:       dq 0

fb_addr:        dq 0
fb_width:       dd 0
fb_height:      dd 0
fb_pitch:       dd 0
fb_r_shift:     db 16
fb_g_shift:     db 8
fb_b_shift:     db 0
                db 0

align 8
boot_info:
    times 48 db 0

; GUIDs
align 8
guid_loaded_image:
    dd 0x5B1B31A1
    dw 0x9562, 0x11D2
    db 0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B

guid_simple_fs:
    dd 0x964E5B22
    dw 0x6459, 0x11D2
    db 0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B

guid_gop:
    dd 0x9042A9DE
    dw 0x23DC, 0x4A38
    db 0x96, 0xFB, 0x7A, 0xDE, 0xD0, 0x80, 0x51, 0x6A

; UTF-16LE strings
align 2
kernel_path:
    dw '\','K','E','R','N','E','L','.','B','I','N',0
msg_banner:
    dw 'H','u','d','s','o','n','O','S',' ','U','E','F','I',' ','B','o','o','t','l','o','a','d','e','r',13,10,0
msg_gop_ok:
    dw 'G','O','P',' ','f','r','a','m','e','b','u','f','f','e','r',' ','r','e','a','d','y','.',13,10,0
msg_loaded:
    dw 'K','e','r','n','e','l',' ','l','o','a','d','e','d',',',' ','j','u','m','p','i','n','g',' ','t','o',' ','x','8','6','_','6','4',' ','k','e','r','n','e','l','.','.','.',13,10,0
msg_err_li:
    dw 'E','R','R',':',' ','L','o','a','d','e','d','I','m','a','g','e',13,10,0
msg_err_fs:
    dw 'E','R','R',':',' ','S','i','m','p','l','e','F','S',13,10,0
msg_err_open:
    dw 'E','R','R',':',' ','O','p','e','n',' ','K','E','R','N','E','L','.','B','I','N',13,10,0
msg_err_read:
    dw 'E','R','R',':',' ','R','e','a','d',' ','K','E','R','N','E','L','.','B','I','N',13,10,0
msg_err_mmap:
    dw 'E','R','R',':',' ','G','e','t','M','e','m','o','r','y','M','a','p',13,10,0

; Pad section to FILE_ALIGN (0x200)
section_end_unaligned:
times ((($ - section_start) + FILE_ALIGN - 1) & ~(FILE_ALIGN - 1)) - ($ - section_start) db 0
section_raw_size equ ($ - section_start)
