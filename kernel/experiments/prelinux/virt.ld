ENTRY(_start)
MEMORY { ram (rwx) : ORIGIN = 0x41000000, LENGTH = 16M }
SECTIONS {
    .text : { KEEP(*(.text.start)) *(.text*) *(.rodata*) } > ram
    .data : { *(.data*) } > ram
    .bss (NOLOAD) : {
        . = ALIGN(8);
        zero_start = .;
        *(.bss*) *(COMMON)
        . = ALIGN(8);
        zero_end = .;
        . += 64K;
        stack_top = .;
    } > ram
}
