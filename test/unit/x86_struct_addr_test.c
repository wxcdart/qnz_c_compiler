/* Sprints 659 and 672: element address reuse and refusal controls. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc.h"

#define BODY "{for(int i=0;i<n;++i){p[i].x+=p[i].y;p[i].y^=p[i].x>>3;if(p[i].flags&1)p[i].id++;}}"
static const char matched[] = "typedef struct{long x,y;int id,flags;} P;void f(P *p,int n)" BODY;
static const char different_stride[] = "typedef struct{long x,y,z;int id,flags;} P;void f(P *p,int n)" BODY;
static const char volatile_base[] = "typedef struct{long x,y;int id,flags;} P;void f(P *volatile p,int n)" BODY;
static const char escaped_base[] = "typedef struct{long x,y;int id,flags;} P;void g(P **);"
    "void f(P *p,int n){g(&p);for(int i=0;i<n;++i){p[i].x+=p[i].y;p[i].y^=p[i].x>>3;if(p[i].flags&1)p[i].id++;}}";

static int multiplies(const char *src, int level) {
    ZeroCCCompiler *c = calloc(1, sizeof *c);
    char *text = NULL;
    size_t len = 0;
    if (!c) return -1;
    c->tgt.isa = ISA_X86_64;
    c->opts.omit_frame_pointer = -1;
    c->opts.opt_level = level;
    c->asm_st.emit = 1;
    c->asm_st.out = open_memstream(&text, &len);
    if (!c->asm_st.out) { free(c); return -1; }
    char *prep = zero_cc_preprocess(src, NULL);
    if (prep) {
        zero_cc_tokenize_c99(prep, c);
        free(prep);
        zero_cc_compile_c99(c);
    }
    fclose(c->asm_st.out);
    c->asm_st.out = NULL;
    int result = -1;
    if (len && !c->diag.had_error) {
        result = 0;
        const char *p = text;
        while ((p = strstr(p, "\timulq\t"))) { ++result; ++p; }
    }
    free(text);
    zero_cc_compiler_free(c);
    return result;
}

static int check(const char *name, const char *src, int level, int want) {
    int actual = multiplies(src, level);
    printf("%s %s (%d multiplies)\n", actual == want ? "ok" : "FAIL", name, actual);
    return actual == want;
}

int main(void) {
    int ok = check("O2 shares the element base through the conditional ID update", matched, 2, 1);
    ok &= check("O3 shares the element base through the conditional ID update", matched, 3, 1);
    ok &= check("lower optimization keeps the old addressing", matched, 1, 6);
    ok &= check("different stride refused", different_stride, 2, 6);
    ok &= check("volatile pointer refused", volatile_base, 2, 6);
    ok &= check("escaped pointer slot refused", escaped_base, 2, 6);
    return !ok;
}
