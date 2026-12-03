.arm
.section .text.nro_header,"ax",%progbits
.global nro_start
nro_start:
    .word 0
    .word dynamic_record - nro_start
    .zero 120

.section .rodata.nro_module,"a",%progbits
.balign 4
dynamic_record:
    .ascii "MOD0"
    .word menu_dynamic - dynamic_record
    .word menu_bss - dynamic_record
    .word menu_bss_end - dynamic_record
    .zero 8
    .word loader_workspace - dynamic_record

.section .bss.nro_workspace,"aw",%nobits
.balign 8
loader_workspace:
    .zero 208

.text
.global init
.global fini
.type init,%function
.type fini,%function
init:
fini:
    bx lr

#ifdef MENU_ANDROID
.global menu_query_memory
.hidden menu_query_memory
.type menu_query_memory,%function
menu_query_memory:
    svc #6
    bx lr
#endif

.section .note.GNU-stack,"",%progbits
