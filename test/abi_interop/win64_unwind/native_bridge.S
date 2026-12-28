/* Native Win64 caller with a known continuation and known nonvolatile values.
 * int call_candidate(entry_fn entry, visit_fn visit, void *ctx) */
    .intel_syntax noprefix

    .section .rdata,"dr"
    .p2align 4
seed6:
    .quad 0x102a45016c5340b5, 0x7f0faffb002251de
seed15:
    .quad 0x5a506f3ff681c28e, 0x761d959833b937c2

    .text
    .globl call_candidate
    .def call_candidate; .scl 2; .type 32; .endef
    .seh_proc call_candidate
call_candidate:
    push rbx
    .seh_pushreg rbx
    push r12
    .seh_pushreg r12
    sub rsp, 72
    .seh_stackalloc 72
    movaps xmmword ptr [rsp+32], xmm6
    .seh_savexmm xmm6, 32
    movaps xmmword ptr [rsp+48], xmm15
    .seh_savexmm xmm15, 48
    .seh_endprologue

    mov r10, rcx
    mov rcx, rdx
    mov rdx, r8
    lea r11, [rip+candidate_return]
    mov qword ptr [rip+expected_rip], r11
    mov qword ptr [rip+expected_rsp], rsp
    movabs rbx, 0x123456789abcdef0
    movabs r12, 0x24728394a5b6c7d8
    movaps xmm6, xmmword ptr [rip+seed6]
    movaps xmm15, xmmword ptr [rip+seed15]
    call r10
candidate_return:
    movabs r11, 0x123456789abcdef0
    cmp rbx, r11
    jne failed
    movabs r11, 0x24728394a5b6c7d8
    cmp r12, r11
    jne failed
    movaps xmm0, xmm6
    pcmpeqb xmm0, xmmword ptr [rip+seed6]
    pmovmskb r11d, xmm0
    cmp r11d, 0xffff
    jne failed
    movaps xmm0, xmm15
    pcmpeqb xmm0, xmmword ptr [rip+seed15]
    pmovmskb r11d, xmm0
    cmp r11d, 0xffff
    je done
failed:
    mov eax, -901
done:
    movaps xmm6, xmmword ptr [rsp+32]
    movaps xmm15, xmmword ptr [rsp+48]
    add rsp, 72
    pop r12
    pop rbx
    ret
    .seh_endproc
