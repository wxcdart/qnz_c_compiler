    .section .rodata.values,"a",%progbits
    .balign 4
    .global values, center
    .type values,%object
values:
    .word 11
center:
    .word 22,33
    .size values,.-values

    .section .rodata.slots,"a",%progbits
    .balign 4
    .global negative
    .type negative,%object
negative:
    .word center-4
    .size negative,4
    .ifndef USE_RELA
    .global positive, unchanged
    .type positive,%object
    .type unchanged,%object
positive:
    .word center+4
    .size positive,4
unchanged:
    .word center
    .size unchanged,4
    .endif
    .section .note.GNU-stack,"",%progbits
