; ============================================================================
; HudsonOS Kernel Entry Stub (x86_64 Long Mode)
; Placed at the very beginning of kernel.bin (physical address 0x100000).
;
; Entry contract (both BIOS Stage 2 and UEFI BOOTX64.EFI):
;   - CPU is in 64-bit Long Mode with interrupts disabled
;   - First 4 GiB is identity-mapped (2 MiB pages)
;   - RDI = pointer to BootInfo struct (System V AMD64 ABI)
; ============================================================================

BITS 64

section .text.boot
global _start
extern kernel_main
extern __bss_start
extern __bss_end

_start:
    cli
    cld

    ; Preserve BootInfo* across BSS clearing
    mov r12, rdi

    ; Enable SSE / XMM (required because GCC -O2 emits SSE instructions;
    ; UEFI enables this by default, BIOS cdboot does not)
    mov rax, cr0
    and ax, 0xFFFB      ; clear CR0.EM (bit 2)
    or  ax, 0x0002      ; set CR0.MP (bit 1)
    mov cr0, rax
    mov rax, cr4
    or  rax, (1 << 9) | (1 << 10) ; CR4.OSFXSR | CR4.OSXMMEXCPT
    mov cr4, rax

    ; Zero .bss section
    lea rdi, [rel __bss_start]
    lea rcx, [rel __bss_end]
    sub rcx, rdi
    xor eax, eax
    rep stosb

    ; Set up dedicated 64 KiB kernel stack (16-byte aligned)
    lea rsp, [rel kernel_stack_top]

    ; Call C++ kernel entry point: kernel_main(const BootInfo* info)
    mov rdi, r12
    call kernel_main

.hang:
    cli
    hlt
    jmp .hang

section .bss
align 16
kernel_stack_bottom:
    resb 65536
kernel_stack_top:

section .note.GNU-stack noalloc noexec nowrite progbits
