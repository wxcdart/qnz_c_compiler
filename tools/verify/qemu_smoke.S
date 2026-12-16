/* Independent freestanding Linux guest: write the marker, then exit zero. */
    .text
smoke_msg:
    .ascii "zerocc-qemu-smoke\n"
    .equ smoke_len, . - smoke_msg
    .p2align 2
    .globl _start
#if defined(__arm__)
    .syntax unified
    .arm
#endif
_start:
#if defined(__x86_64__)
    mov $1, %eax
    mov $1, %edi
    lea smoke_msg(%rip), %rsi
    mov $smoke_len, %edx
    syscall
    mov $60, %eax
    xor %edi, %edi
    syscall
#elif defined(__aarch64__)
    mov x8, #64
    mov x0, #1
    adr x1, smoke_msg
    mov x2, #smoke_len
    svc #0
    mov x8, #93
    mov x0, #0
    svc #0
#elif defined(__arm__)
    mov r7, #4
    mov r0, #1
    adr r1, smoke_msg
    mov r2, #smoke_len
    svc #0
    mov r7, #1
    mov r0, #0
    svc #0
#elif defined(__riscv)
    li a7, 64
    li a0, 1
    lla a1, smoke_msg
    li a2, smoke_len
    ecall
    li a7, 93
    li a0, 0
    ecall
#else
# error unsupported QEMU smoke guest architecture
#endif
    .section .note.GNU-stack,""
