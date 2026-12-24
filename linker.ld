OUTPUT_FORMAT("elf32-sh")
OUTPUT_ARCH(sh)
ENTRY(master_start)
MEMORY { SDRAM (rwx) : ORIGIN = 0x06000000, LENGTH = 0x3e000 }
SECTIONS
{
    .startup : { KEEP(*(.startup)) } > SDRAM
    .text : { *(.text*) *(.rodata*) } > SDRAM
    /* Nothing runs global constructors: every global must be constinit. */
    .ctors : { __ctors_start = .; KEEP(*(.ctors*)) KEEP(*(.init_array*)) __ctors_end = .; } > SDRAM
    .data : { *(.data*) . = ALIGN(4); } > SDRAM
    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss*) *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > SDRAM
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
    ASSERT(__ctors_start == __ctors_end, "Global constructors are not supported; use constinit")
    ASSERT(master_start == 0x06000400, "Master entry must match ROM header")
    ASSERT(slave_start == 0x06000480, "Slave entry must match ROM header")
}
