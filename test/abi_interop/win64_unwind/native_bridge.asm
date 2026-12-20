; Native Win64 caller with known continuation and nonvolatile values.
EXTERN expected_rip:QWORD
EXTERN expected_rsp:QWORD
PUBLIC call_candidate

.DATA
ALIGN 16
seed6 QWORD 102a45016c5340b5h, 7f0faffb002251deh
seed15 QWORD 5a506f3ff681c28eh, 761d959833b937c2h

.CODE
call_candidate PROC FRAME
    push rbx
    .pushreg rbx
    push r12
    .pushreg r12
    sub rsp, 72
    .allocstack 72
    movaps xmmword ptr [rsp+32], xmm6
    .savexmm128 xmm6, 32
    movaps xmmword ptr [rsp+48], xmm15
    .savexmm128 xmm15, 48
    .endprolog

    mov r10, rcx
    mov rcx, rdx
    mov rdx, r8
    lea r11, [candidate_return]
    mov qword ptr [expected_rip], r11
    mov qword ptr [expected_rsp], rsp
    mov rbx, 123456789abcdef0h
    mov r12, 24728394a5b6c7d8h
    movaps xmm6, xmmword ptr [seed6]
    movaps xmm15, xmmword ptr [seed15]
    call r10
candidate_return:
    mov r11, 123456789abcdef0h
    cmp rbx, r11
    jne failed
    mov r11, 24728394a5b6c7d8h
    cmp r12, r11
    jne failed
    movaps xmm0, xmm6
    pcmpeqb xmm0, xmmword ptr [seed6]
    pmovmskb r11d, xmm0
    cmp r11d, 0ffffh
    jne failed
    movaps xmm0, xmm15
    pcmpeqb xmm0, xmmword ptr [seed15]
    pmovmskb r11d, xmm0
    cmp r11d, 0ffffh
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
call_candidate ENDP
END
