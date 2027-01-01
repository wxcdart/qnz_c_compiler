#ifndef ZERO_CC_LINKER_PE_ENTRY_STUB_H
#define ZERO_CC_LINKER_PE_ENTRY_STUB_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Sprint 1585: PE entry stub command-line parsing.
 *
 * Emits code that reserves an argv array on the stack (1024 pointers
 * above the shadow space), calls GetCommandLineA, and parses the
 * command line in place with the usual Windows rules: spaces and tabs
 * separate arguments, double quotes group (and are removed), and
 * backslashes are literal except before a quote, where 2n of them
 * yield n backslashes plus a grouping quote and 2n+1 yield n
 * backslashes plus a literal quote. On exit r12 = argc and rbx = argv
 * (NULL terminated); both are callee-saved, so constructors may run
 * between the parse and the call to main. The stack reservation is
 * probed page by page (the __chkstk contract) before use.
 *
 * Returns the offset just past the emitted code; the caller reserves
 * PE_ARGV_STUB_RESERVE bytes for the parse plus its own tail. */
#define PE_ARGV_STUB_RESERVE 512

typedef struct {
    uint8_t *dst;
    size_t at;
    size_t fix_at[32];
    int fix_label[32];
    int nfix;
    size_t labels[24];
} PeStubEmit;

static inline void pe_stub_bs(PeStubEmit *e, const uint8_t *bs, size_t n) {
    memcpy(e->dst + e->at, bs, n);
    e->at += n;
}
#define PE_BS(e, ...) do { \
    static const uint8_t bs_[] = {__VA_ARGS__}; \
    pe_stub_bs((e), bs_, sizeof(bs_)); \
} while (0)

/* cc == 0: jmp rel32; else jcc rel32 (0F cc). Patched at the end. */
static inline void pe_stub_jump(PeStubEmit *e, uint8_t cc, int label) {
    if (cc == 0) e->dst[e->at++] = 0xE9;
    else { e->dst[e->at++] = 0x0F; e->dst[e->at++] = cc; }
    e->fix_label[e->nfix] = label;
    e->fix_at[e->nfix++] = e->at;
    e->at += 4;
}

enum {
    PE_LBL_PROBE, PE_LBL_SKIP_WS, PE_LBL_INC_SKIP, PE_LBL_CHECK_END,
    PE_LBL_ARG, PE_LBL_CHAR, PE_LBL_QUOTE, PE_LBL_MAYBE, PE_LBL_EMIT,
    PE_LBL_BS, PE_LBL_BS_LOOP, PE_LBL_BS_DONE, PE_LBL_BS_EMIT,
    PE_LBL_BS_AFTER, PE_LBL_BS_TOGGLE, PE_LBL_BS_PLAIN, PE_LBL_END_ARG,
    PE_LBL_FINAL, PE_LBL_DONE
};
#define PE_JE 0x84
#define PE_JNE 0x85
#define PE_JA 0x87
#define PE_JAE 0x83

static inline size_t pe_emit_argv_parse(uint8_t *dst, size_t at,
                                        uint32_t text_rva,
                                        uint32_t getcmd_iat_rva) {
    PeStubEmit s;
    memset(&s, 0, sizeof(s));
    s.dst = dst;
    s.at = at;
    PeStubEmit *e = &s;

    PE_BS(e, 0x48, 0x81, 0xEC, 0x28, 0x20, 0x00, 0x00);       /* sub rsp,8232 */
    PE_BS(e, 0x48, 0x8D, 0x84, 0x24, 0x00, 0x20, 0x00, 0x00); /* lea rax,[rsp+8192] */
    e->labels[PE_LBL_PROBE] = e->at;
    PE_BS(e, 0x48, 0x2D, 0x00, 0x10, 0x00, 0x00); /* sub rax,4096 */
    PE_BS(e, 0x80, 0x38, 0x00);                   /* cmp byte [rax],0 */
    PE_BS(e, 0x48, 0x39, 0xE0);                   /* cmp rax,rsp */
    pe_stub_jump(e, PE_JA, PE_LBL_PROBE);
    PE_BS(e, 0xFF, 0x15);                         /* call GetCommandLineA */
    int32_t disp = (int32_t)(getcmd_iat_rva - (text_rva + (uint32_t)e->at + 4));
    memcpy(dst + e->at, &disp, 4);
    e->at += 4;
    PE_BS(e, 0x48, 0x89, 0xC6);                   /* mov rsi,rax */
    PE_BS(e, 0x48, 0x89, 0xC7);                   /* mov rdi,rax */
    PE_BS(e, 0x48, 0x8D, 0x5C, 0x24, 0x28);       /* lea rbx,[rsp+40] */
    PE_BS(e, 0x45, 0x31, 0xE4);                   /* xor r12d,r12d */

    e->labels[PE_LBL_SKIP_WS] = e->at;
    PE_BS(e, 0x8A, 0x06);                         /* mov al,[rsi] */
    PE_BS(e, 0x3C, 0x20);                         /* cmp al,' ' */
    pe_stub_jump(e, PE_JE, PE_LBL_INC_SKIP);
    PE_BS(e, 0x3C, 0x09);                         /* cmp al,'\t' */
    pe_stub_jump(e, PE_JNE, PE_LBL_CHECK_END);
    e->labels[PE_LBL_INC_SKIP] = e->at;
    PE_BS(e, 0x48, 0xFF, 0xC6);                   /* inc rsi */
    pe_stub_jump(e, 0, PE_LBL_SKIP_WS);

    e->labels[PE_LBL_CHECK_END] = e->at;
    PE_BS(e, 0x84, 0xC0);                         /* test al,al */
    pe_stub_jump(e, PE_JE, PE_LBL_DONE);

    e->labels[PE_LBL_ARG] = e->at;
    PE_BS(e, 0x49, 0x81, 0xFC, 0xFF, 0x03, 0x00, 0x00); /* cmp r12,1023 */
    pe_stub_jump(e, PE_JAE, PE_LBL_DONE);
    PE_BS(e, 0x4A, 0x89, 0x3C, 0xE3);             /* mov [rbx+r12*8],rdi */
    PE_BS(e, 0x49, 0xFF, 0xC4);                   /* inc r12 */
    PE_BS(e, 0x45, 0x31, 0xC0);                   /* xor r8d,r8d (in quote) */

    e->labels[PE_LBL_CHAR] = e->at;
    PE_BS(e, 0x8A, 0x06);                         /* mov al,[rsi] */
    PE_BS(e, 0x84, 0xC0);                         /* test al,al */
    pe_stub_jump(e, PE_JE, PE_LBL_FINAL);
    PE_BS(e, 0x3C, 0x22);                         /* cmp al,'"' */
    pe_stub_jump(e, PE_JE, PE_LBL_QUOTE);
    PE_BS(e, 0x3C, 0x5C);                         /* cmp al,'\\' */
    pe_stub_jump(e, PE_JE, PE_LBL_BS);
    PE_BS(e, 0x3C, 0x20);
    pe_stub_jump(e, PE_JE, PE_LBL_MAYBE);
    PE_BS(e, 0x3C, 0x09);
    pe_stub_jump(e, PE_JE, PE_LBL_MAYBE);

    e->labels[PE_LBL_EMIT] = e->at;
    PE_BS(e, 0x88, 0x07);                         /* mov [rdi],al */
    PE_BS(e, 0x48, 0xFF, 0xC7);                   /* inc rdi */
    PE_BS(e, 0x48, 0xFF, 0xC6);                   /* inc rsi */
    pe_stub_jump(e, 0, PE_LBL_CHAR);

    e->labels[PE_LBL_QUOTE] = e->at;
    PE_BS(e, 0x41, 0x83, 0xF0, 0x01);             /* xor r8d,1 */
    PE_BS(e, 0x48, 0xFF, 0xC6);                   /* inc rsi */
    pe_stub_jump(e, 0, PE_LBL_CHAR);

    e->labels[PE_LBL_MAYBE] = e->at;
    PE_BS(e, 0x45, 0x85, 0xC0);                   /* test r8d,r8d */
    pe_stub_jump(e, PE_JNE, PE_LBL_EMIT);
    pe_stub_jump(e, 0, PE_LBL_END_ARG);

    e->labels[PE_LBL_BS] = e->at;
    PE_BS(e, 0x31, 0xC9);                         /* xor ecx,ecx */
    e->labels[PE_LBL_BS_LOOP] = e->at;
    PE_BS(e, 0x80, 0x3C, 0x0E, 0x5C);             /* cmp byte [rsi+rcx],'\\' */
    pe_stub_jump(e, PE_JNE, PE_LBL_BS_DONE);
    PE_BS(e, 0x48, 0xFF, 0xC1);                   /* inc rcx */
    pe_stub_jump(e, 0, PE_LBL_BS_LOOP);

    e->labels[PE_LBL_BS_DONE] = e->at;
    PE_BS(e, 0x80, 0x3C, 0x0E, 0x22);             /* cmp byte [rsi+rcx],'"' */
    pe_stub_jump(e, PE_JNE, PE_LBL_BS_PLAIN);
    PE_BS(e, 0x48, 0x89, 0xCA);                   /* mov rdx,rcx */
    PE_BS(e, 0x48, 0xD1, 0xEA);                   /* shr rdx,1 */
    e->labels[PE_LBL_BS_EMIT] = e->at;
    PE_BS(e, 0x48, 0x85, 0xD2);                   /* test rdx,rdx */
    pe_stub_jump(e, PE_JE, PE_LBL_BS_AFTER);
    PE_BS(e, 0xC6, 0x07, 0x5C);                   /* mov byte [rdi],'\\' */
    PE_BS(e, 0x48, 0xFF, 0xC7);                   /* inc rdi */
    PE_BS(e, 0x48, 0xFF, 0xCA);                   /* dec rdx */
    pe_stub_jump(e, 0, PE_LBL_BS_EMIT);

    e->labels[PE_LBL_BS_AFTER] = e->at;
    PE_BS(e, 0x48, 0x8D, 0x74, 0x0E, 0x01);       /* lea rsi,[rsi+rcx+1] */
    PE_BS(e, 0xF6, 0xC1, 0x01);                   /* test cl,1 */
    pe_stub_jump(e, PE_JE, PE_LBL_BS_TOGGLE);
    PE_BS(e, 0xC6, 0x07, 0x22);                   /* mov byte [rdi],'"' */
    PE_BS(e, 0x48, 0xFF, 0xC7);                   /* inc rdi */
    pe_stub_jump(e, 0, PE_LBL_CHAR);

    e->labels[PE_LBL_BS_TOGGLE] = e->at;
    PE_BS(e, 0x41, 0x83, 0xF0, 0x01);             /* xor r8d,1 */
    pe_stub_jump(e, 0, PE_LBL_CHAR);

    e->labels[PE_LBL_BS_PLAIN] = e->at;
    PE_BS(e, 0x48, 0x85, 0xC9);                   /* test rcx,rcx */
    pe_stub_jump(e, PE_JE, PE_LBL_CHAR);
    PE_BS(e, 0xC6, 0x07, 0x5C);                   /* mov byte [rdi],'\\' */
    PE_BS(e, 0x48, 0xFF, 0xC7);                   /* inc rdi */
    PE_BS(e, 0x48, 0xFF, 0xC6);                   /* inc rsi */
    PE_BS(e, 0x48, 0xFF, 0xC9);                   /* dec rcx */
    pe_stub_jump(e, 0, PE_LBL_BS_PLAIN);

    e->labels[PE_LBL_END_ARG] = e->at;
    PE_BS(e, 0xC6, 0x07, 0x00);                   /* mov byte [rdi],0 */
    PE_BS(e, 0x48, 0xFF, 0xC7);                   /* inc rdi */
    PE_BS(e, 0x48, 0xFF, 0xC6);                   /* inc rsi (past separator) */
    pe_stub_jump(e, 0, PE_LBL_SKIP_WS);

    e->labels[PE_LBL_FINAL] = e->at;
    PE_BS(e, 0xC6, 0x07, 0x00);                   /* mov byte [rdi],0 */

    e->labels[PE_LBL_DONE] = e->at;
    PE_BS(e, 0x4A, 0xC7, 0x04, 0xE3, 0x00, 0x00, 0x00, 0x00); /* mov qword [rbx+r12*8],0 */

    for (int i = 0; i < e->nfix; i++) {
        int32_t rel = (int32_t)(e->labels[e->fix_label[i]] - (e->fix_at[i] + 4));
        memcpy(dst + e->fix_at[i], &rel, 4);
    }
    return e->at;
}

/* mov rcx,r12; mov rdx,rbx — argc/argv into the first two registers. */
static inline size_t pe_emit_argv_regs(uint8_t *dst, size_t at) {
    static const uint8_t bs[] = {0x4C, 0x89, 0xE1, 0x48, 0x89, 0xDA};
    memcpy(dst + at, bs, sizeof(bs));
    return at + sizeof(bs);
}

/* call main; mov ecx,eax; call [ExitProcess]; ret. */
static inline size_t pe_emit_entry_tail(uint8_t *dst, size_t at, uint32_t text_rva,
                                        uint32_t main_rva, uint32_t exit_iat_rva) {
    dst[at++] = 0xE8;
    int32_t disp = (int32_t)(main_rva - (text_rva + (uint32_t)at + 4));
    memcpy(dst + at, &disp, 4);
    at += 4;
    dst[at++] = 0x89; dst[at++] = 0xC1; /* mov ecx,eax */
    dst[at++] = 0xFF; dst[at++] = 0x15;
    disp = (int32_t)(exit_iat_rva - (text_rva + (uint32_t)at + 4));
    memcpy(dst + at, &disp, 4);
    at += 4;
    dst[at++] = 0xC3;
    return at;
}

#endif
