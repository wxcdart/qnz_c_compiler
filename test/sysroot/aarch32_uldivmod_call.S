/* Ordinary AAPCS argument passing; save both special RTABI outputs. */
.syntax unified
.arm
.text
.p2align 2
.global call_uldivmod
.type call_uldivmod, %function
call_uldivmod:
    push {r4, lr}
    ldr  r4, [sp, #8]
    bl   __aeabi_uldivmod
    str  r0, [r4]
    str  r1, [r4, #4]
    str  r2, [r4, #8]
    str  r3, [r4, #12]
    pop  {r4, pc}
.size call_uldivmod, . - call_uldivmod
.section .note.GNU-stack,"",%progbits
