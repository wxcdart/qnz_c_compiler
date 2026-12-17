.section .text.boot,"ax"
.global _start
_start:
    mrs x0, CurrentEL
    cmp x0,#4
    b.ne unsupported
    ldr x0, =0x41000000
    mov sp,x0
    adr x0,vectors
    msr vbar_el1,x0
    mov x0,#0x300000
    msr cpacr_el1,x0
    mrs x0,sctlr_el1
    orr x0,x0,#2
    msr sctlr_el1,x0
    isb
    bl run
    b finish
unsupported:
    mov x0,#242
    b finish
.p2align 11
vectors:
.rept 16
    b fault
    .balign 128
.endr
fault:
    mrs x0,esr_el1
    and x0,x0,#63
    add x0,x0,#100
finish:
    mov x2,#0x26
    movk x2,#2,lsl #16
    stp x2,x0,[sp,#-16]!
    mov x1,sp
    mov x0,#0x20
    hlt #0xf000
    b .
