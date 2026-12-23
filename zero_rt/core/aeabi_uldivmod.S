/* AArch32 RTABI unsigned 64-bit division. Arguments are n in r0:r1
 * and d in r2:r3 (low word first). Return q in r0:r1 and r in r2:r3. */
.syntax unified
.arm
.text
.p2align 2
.global __aeabi_uldivmod
.type __aeabi_uldivmod, %function
__aeabi_uldivmod:
    orrs    ip, r2, r3
    beq     .Ldiv_zero
    push    {r4, r5, r6, lr}
    mov     r4, #0
    mov     r5, #0
    mov     r6, #64
.Ldivide_bit:
    /* Shift one bit of the dividend into the remainder. The remainder
     * is at most the prefix consumed so far, so this shift fits. The
     * vacated low bit is the next quotient bit. */
    adds    r0, r0, r0
    adcs    r1, r1, r1
    adcs    r4, r4, r4
    adc     r5, r5, r5
    cmp     r5, r3
    cmpeq   r4, r2
    blo     .Lnext_bit
    subs    r4, r4, r2
    sbc     r5, r5, r3
    orr     r0, r0, #1
.Lnext_bit:
    subs    r6, r6, #1
    bne     .Ldivide_bit
    mov     r2, r4
    mov     r3, r5
    pop     {r4, r5, r6, pc}
.Ldiv_zero:
    /* Keep the numerator as remainder. Call the RTABI hook with
     * zero for 0/0 and the unsigned limit for a nonzero numerator. */
    push    {r0, r1, r4, lr}
    orrs    ip, r0, r1
    mvnne   r0, #0
    mvnne   r1, #0
    bl      __aeabi_ldiv0
    pop     {r2, r3, r4, pc}
.size __aeabi_uldivmod, . - __aeabi_uldivmod

/* Default hook returns its argument. An application may override it. */
.section .text.aeabi_ldiv0,"ax",%progbits
.p2align 2
.weak __aeabi_ldiv0
.type __aeabi_ldiv0, %function
__aeabi_ldiv0:
    bx      lr
.size __aeabi_ldiv0, . - __aeabi_ldiv0
.section .note.GNU-stack,"",%progbits
