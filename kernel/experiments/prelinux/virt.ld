ENTRY(_start)
MEMORY { ram (rwx) : ORIGIN = 0x41000000, LENGTH = 16M }
PHDRS {
    code PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}
SECTIONS {
    .text : { KEEP(*(.text.start)) *(.text*) *(.rodata*) } > ram :code
    .data : { *(.data*) } > ram :data
    .bss (NOLOAD) : {
        . = ALIGN(8);
        zero_start = .;
        *(.bss*) *(COMMON)
        . = ALIGN(8);
        zero_end = .;
        . += 64K;
        stack_top = .;
    } > ram :data
}
