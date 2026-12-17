/* Sprint 658: check the compiler-produced x86-64 text, not just the matcher. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc.h"

static const char matched[] =
    "void f(int *d,const int *s,int n,int k) {"
    "for(int i=0;i<n;++i) d[i]=s[i]*k+1; }";
static const char extra_use[] =
    "void f(int *d,const int *s,int n,int k) {"
    "for(int i=0;i<n;++i) d[i]=s[i]*k+1; if(n>0) d[0]+=k; }";
static const char volatile_count[] =
    "void f(int *d,const int *s,volatile int n,int k) {"
    "for(int i=0;i<n;++i) d[i]=s[i]*k+1; }";
static const char microsoft[] =
    "__attribute__((ms_abi)) void f(int *d,const int *s,int n,int k) {"
    "for(int i=0;i<n;++i) d[i]=s[i]*k+1; }";

static int check(const char *name, const char *src, int level, bool expected) {
    ZeroCCCompiler *c = calloc(1, sizeof *c);
    char *asm_text = NULL;
    size_t len = 0;
    if (!c) return 0;
    c->tgt.isa = ISA_X86_64;
    c->opts.omit_frame_pointer = -1;
    c->opts.opt_level = level;
    c->asm_st.emit = 1;
    c->asm_st.out = open_memstream(&asm_text, &len);
    if (!c->asm_st.out) { free(c); return 0; }
    char *prep = zero_cc_preprocess(src, NULL);
    if (prep) {
        zero_cc_tokenize_c99(prep, c);
        free(prep);
        zero_cc_compile_c99(c);
    }
    fclose(c->asm_st.out);
    c->asm_st.out = NULL;
    bool found = asm_text && strstr(asm_text, "movq\t%rdi,%r9") &&
                 strstr(asm_text, "movq\t%rsi,%r8") &&
                 strstr(asm_text, "movslq\t%edx,%rax") &&
                 strstr(asm_text, "movslq\t%ecx,%rcx") &&
                 strstr(asm_text, "cmpq\t%rax, %rsi") &&
                 strstr(asm_text, "imulq\t%rcx,%rbx") &&
                 strstr(asm_text, "(%r8,%rdi,4)") && strstr(asm_text, "(%r9,%rbx,4)");
    int ok = len && !c->diag.had_error && found == expected;
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
    free(asm_text);
    zero_cc_compiler_free(c);
    return ok;
}

int main(void) {
    int ok = check("O2 copy keeps its arguments in registers", matched, 2, true);
    ok &= check("O3 copy keeps its arguments in registers", matched, 3, true);
    ok &= check("below O2 retains old path", matched, 1, false);
    ok &= check("extra parameter uses retain old path", extra_use, 2, false);
    ok &= check("volatile parameter read retains old path", volatile_count, 2, false);
    ok &= check("Microsoft ABI retains old path", microsoft, 2, false);
    return !ok;
}
