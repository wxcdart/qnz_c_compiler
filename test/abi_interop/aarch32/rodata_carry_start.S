    .syntax unified
    .arm
    .text
    .global _start
    .type _start, %function
_start:
    bl aarch32_check_rodata_carry
    mov r7, #1
    svc #0
    .section .note.GNU-stack,"",%progbits
