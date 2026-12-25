/* AArch32 RTABI signed 64-bit division. Arguments are n in r0:r1
 * and d in r2:r3 (low word first). Return q in r0:r1 and r in r2:r3. */
.syntax unified
.arm
.text
.p2align 2
.global __aeabi_ldivmod
.type __aeabi_ldivmod, %function
__aeabi_ldivmod:
    orrs    ip, r2, r3
    beq     .Lsigned_div_zero
    push    {r4, r5, r6, lr}
    mov     r4, r1
    eor     r5, r1, r3

    /* Pass unsigned magnitudes, including the magnitude of INT64_MIN. */
    cmp     r1, #0
    bpl     .Lpositive_numerator
    rsbs    r0, r0, #0
    rsc     r1, r1, #0
.Lpositive_numerator:
    cmp     r3, #0
    bpl     .Lpositive_denominator
    rsbs    r2, r2, #0
    rsc     r3, r3, #0
.Lpositive_denominator:
    bl      __aeabi_uldivmod

    /* Truncate the quotient toward zero; the remainder follows n. */
    cmp     r5, #0
    bpl     .Lpositive_quotient
    rsbs    r0, r0, #0
    rsc     r1, r1, #0
.Lpositive_quotient:
    cmp     r4, #0
    bpl     .Lpositive_remainder
    rsbs    r2, r2, #0
    rsc     r3, r3, #0
.Lpositive_remainder:
    pop     {r4, r5, r6, pc}

.Lsigned_div_zero:
    /* Preserve the numerator as remainder. Give the hook zero for 0/0,
     * or the signed limit matching the numerator's sign. */
    push    {r0, r1, r4, lr}
    cmp     r1, #0
    bmi     .Lnegative_limit
    orrs    ip, r0, r1
    mvnne   r0, #0
    mvnne   r1, #0x80000000
    b       .Lsigned_div0_hook
.Lnegative_limit:
    mov     r0, #0
    mov     r1, #0x80000000
.Lsigned_div0_hook:
    bl      __aeabi_ldiv0
    pop     {r2, r3, r4, pc}
.size __aeabi_ldivmod, . - __aeabi_ldivmod
.section .note.GNU-stack,"",%progbits
