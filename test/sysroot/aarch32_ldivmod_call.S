/* Ordinary AAPCS argument passing; save both special RTABI outputs. */
.syntax unified
.arm
.text
.p2align 2
.global call_ldivmod
.type call_ldivmod, %function
call_ldivmod:
    push {r4, lr}
    ldr  r4, [sp, #8]
    bl   __aeabi_ldivmod
    str  r0, [r4]
    str  r1, [r4, #4]
    str  r2, [r4, #8]
    str  r3, [r4, #12]
    pop  {r4, pc}
.size call_ldivmod, . - call_ldivmod
.section .note.GNU-stack,"",%progbits
