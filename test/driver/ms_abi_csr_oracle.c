/* Host-compiled caller: seed every Win64 nonvolatile GPR, call, compare. */
#include <stdint.h>
#include <stdio.h>

typedef uint64_t (*fn6)(void);
uint64_t csr_params(void), csr_locals(void), csr_pressure(void);
uint64_t csr_call(fn6 fn, uint64_t *result);

__asm__(
    ".text\n"
    ".globl csr_call\n"
    "csr_call:\n"
    "  push %rbx\n  push %rbp\n  push %r12\n  push %r13\n"
    "  push %r14\n  push %r15\n  push %rsi\n"
    "  sub $64, %rsp\n"
    "  mov %rdi, %rax\n"
    "  mov $0x1111, %rbx\n  mov $0x2222, %rbp\n  mov $0x3333, %rsi\n"
    "  mov $0x4444, %rdi\n  mov $0x5555, %r12\n  mov $0x6666, %r13\n"
    "  mov $0x7777, %r14\n  mov $0x8888, %r15\n"
    "  mov $7, %rcx\n  mov $11, %rdx\n  mov $256, %r8\n  mov $5, %r9\n"
    "  movq $99, 32(%rsp)\n  movq $13, 40(%rsp)\n"
    "  call *%rax\n"
    "  mov 64(%rsp), %rcx\n  mov %rax, (%rcx)\n"
    "  xor %eax, %eax\n"
    "  cmp $0x1111, %rbx\n  je 1f\n  or $1, %eax\n1:\n"
    "  cmp $0x2222, %rbp\n  je 1f\n  or $2, %eax\n1:\n"
    "  cmp $0x3333, %rsi\n  je 1f\n  or $4, %eax\n1:\n"
    "  cmp $0x4444, %rdi\n  je 1f\n  or $8, %eax\n1:\n"
    "  cmp $0x5555, %r12\n  je 1f\n  or $16, %eax\n1:\n"
    "  cmp $0x6666, %r13\n  je 1f\n  or $32, %eax\n1:\n"
    "  cmp $0x7777, %r14\n  je 1f\n  or $64, %eax\n1:\n"
    "  cmp $0x8888, %r15\n  je 1f\n  or $128, %eax\n1:\n"
    "  add $64, %rsp\n"
    "  pop %rsi\n  pop %r15\n  pop %r14\n  pop %r13\n  pop %r12\n"
    "  pop %rbp\n  pop %rbx\n"
    "  ret\n");

int main(void) {
    fn6 fns[] = { (fn6)csr_params, (fn6)csr_locals, (fn6)csr_pressure };
    for (int i = 0; i < 3; i++) {
        uint64_t r = 0, bad = csr_call(fns[i], &r);
        printf("%llu %llu\n", (unsigned long long)bad, (unsigned long long)r);
    }
    return 0;
}
