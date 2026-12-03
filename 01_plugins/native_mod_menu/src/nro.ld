OUTPUT_FORMAT("elf32-littlearm")
ENTRY(nro_start)

PHDRS {
    executable PT_LOAD FLAGS(5);
    constants PT_LOAD FLAGS(4);
    writable PT_LOAD FLAGS(6);
    metadata PT_DYNAMIC FLAGS(6);
}

SECTIONS {
    . = 0;
    .text : {
        KEEP(*(.text.nro_header))
        *(.text .text.*)
        *(.plt .plt.*)
    } :executable
    . = ALIGN(4096);
    .rodata : { *(.rodata .rodata.*) } :constants
    .hash : { *(.hash) } :constants
    .gnu.hash : { *(.gnu.hash) } :constants
    .dynsym : { *(.dynsym) } :constants
    .dynstr : { *(.dynstr) } :constants
    .rel.dyn : { *(.rel.data* .rel.got* .rel.bss* .rel.dyn) } :constants
    .rel.plt : { *(.rel.plt) } :constants

    . = ALIGN(4096);
    .data : { *(.data .data.* .got .got.* .igot .igot.*) } :writable
    .dynamic : {
        HIDDEN(menu_dynamic = .);
        *(.dynamic)
    } :writable :metadata
    . = ALIGN(4096);
    .bss (NOLOAD) : {
        HIDDEN(menu_bss = .);
        *(.bss .bss.* COMMON)
        . = ALIGN(4096);
        HIDDEN(menu_bss_end = .);
    } :writable

    /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .interp .note*) }
}
