ENTRY(reset_handler)
MEMORY {
    FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 508K
    CONFIG (r) : ORIGIN = 0x0807F000, LENGTH = 4K
    RAM (rwx)  : ORIGIN = 0x20000000, LENGTH = 64K
}
_stack_top = ORIGIN(RAM) + LENGTH(RAM);
_config_start = ORIGIN(CONFIG);
SECTIONS {
    .vectors : { KEEP(*(.vectors)) } > FLASH
    .text : { *(.text*) *(.rodata*) . = ALIGN(4); } > FLASH
    .ARM.exidx : { *(.ARM.exidx*) } > FLASH
    .data : {
        . = ALIGN(4); _data_start = .; *(.data*) . = ALIGN(4); _data_end = .;
    } > RAM AT > FLASH
    _data_load = LOADADDR(.data);
    .bss (NOLOAD) : {
        . = ALIGN(4); _bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); _bss_end = .;
    } > RAM
}
