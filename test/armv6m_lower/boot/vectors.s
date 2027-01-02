@ Cortex-M vector table for the boot test: stack top, reset, then a hang.
    .syntax unified
    .section .vectors, "a"
    .word _stack_top
    .word Reset_Handler
    .word hang          @ NMI
    .word fault         @ HardFault

    .text
    .thumb
    .thumb_func
fault:
    @ semihosting SYS_EXIT with a run-time error reason: a fault must not hang
    movs r0, #0x18
    ldr r1, =0x20023
    bkpt 0xab
    .thumb_func
hang:
    b hang
