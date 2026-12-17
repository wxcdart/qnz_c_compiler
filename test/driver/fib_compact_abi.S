    .text
    .globl fib_abi_probe
    .type fib_abi_probe,@function
fib_abi_probe:
    /* The five pushes align the SysV caller stack. Hold its position
     * in a callee-saved register and use distinct sentinels in the rest. */
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp,%r15
    mov $37,%ebx
    mov $79,%r12d
    mov $101,%r13d
    mov $251,%r14d
    /* An int's unused high register bits need not be sign extended. */
    mov %edi,%edi
    movabs $0x5a5a5a5a00000000,%rax
    or %rax,%rdi
    call loop_fib
    cmp %r15,%rsp
    jne 1f
    cmp $37,%rbx
    jne 1f
    cmp $79,%r12
    jne 1f
    cmp $101,%r13
    jne 1f
    cmp $251,%r14
    jne 1f
    jmp 2f
1:  movabs $0x8000000000000000,%rax
2:  pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    ret
    .size fib_abi_probe, .-fib_abi_probe
    .section .note.GNU-stack,"",@progbits
