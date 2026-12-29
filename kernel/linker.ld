/* ============================================================================
 * HudsonOS Kernel Linker Script
 * Flat binary loaded at physical address 0x00100000 (1 MiB, identity-mapped)
 * ============================================================================ */

ENTRY(_start)

SECTIONS
{
    . = 0x00100000;

    .text ALIGN(4K) :
    {
        *(.text.boot)
        *(.text .text.*)
    }

    .rodata ALIGN(4K) :
    {
        *(.rodata .rodata.*)
    }

    .data ALIGN(4K) :
    {
        *(.data .data.*)
    }

    .bss ALIGN(4K) :
    {
        __bss_start = .;
        *(COMMON)
        *(.bss .bss.*)
        __bss_end = .;
    }

    /DISCARD/ :
    {
        *(.eh_frame)
        *(.comment)
        *(.note.*)
    }
}
