/* SVE predicate spill and fill emitters (Sprint 315). A predicate value lives in a frame
 * slot: STR Pn,[Xm] after the definition and LDR Pn,[Xm] before a consumer. Both
 * twins must exist and agree. Also pins the LD1H/ST1H machine-code words, which used
 * the LD1B/ST1B-to-.s encodings for element size 1 before this sprint. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc.h"
#include "zero_cc/core/buffers.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/isa_backend_sve.h"

static int failures = 0;

static uint32_t last_word(ZeroCCCompiler *c) {
    uint32_t w;
    memcpy(&w, c->out.text_section.data + c->out.text_section.length - 4, 4);
    return w;
}

static void expect_word(const char *name, uint32_t got, uint32_t want) {
    if (got != want) { printf("  FAIL %s: word %08x, want %08x\n", name, got, want); failures++; }
    else printf("  ok %s %08x\n", name, got);
}

static void expect_text(ZeroCCCompiler *c, const char *name, void (*fn)(ZeroCCCompiler *, int, int, FILE *),
                        int pn, int base, const char *want_pn, const char *want_sub) {
    char buf[128] = {0};
    FILE *f = fmemopen(buf, sizeof buf - 1, "w");
    fn(c, pn, base, f);
    fclose(f);
    if (!strstr(buf, want_pn) || !strstr(buf, want_sub)) { printf("  FAIL %s text \"%s\"\n", name, buf); failures++; }
    else printf("  ok %s text\n", name);
}

int main(void) {
    printf("Testing aarch64 SVE predicate spill emitters...\n");
    ZeroCCCompiler *c = calloc(1, sizeof(*c));
    if (!c) return 1;
    aarch64_init_asm_emission(&aarch64_backend);
    c->tgt.isa_backend = &aarch64_backend;
    ZeroCCBackendSVE *S = aarch64_backend.sve;
    if (!S->emit_sve_pstr || !S->emit_sve_pldr || !S->emit_sve_pstr_asm || !S->emit_sve_pldr_asm) {
        printf("  FAIL missing pstr/pldr emitter\n");
        free(c);
        return 1;
    }
    zero_cc_buf_init(&c->out.text_section, 256);
    c->out.text_section.length = 0; S->emit_sve_pstr(c, 1, 1);  expect_word("str p1,[x1]", last_word(c), 0xe5800021u);
    c->out.text_section.length = 0; S->emit_sve_pstr(c, 2, 9);  expect_word("str p2,[x9]", last_word(c), 0xe5800122u);
    c->out.text_section.length = 0; S->emit_sve_pldr(c, 1, 1);  expect_word("ldr p1,[x1]", last_word(c), 0x85800021u);
    c->out.text_section.length = 0; S->emit_sve_pldr(c, 7, 30); expect_word("ldr p7,[x30]", last_word(c), 0x858003c7u);
    c->out.text_section.length = 0; S->emit_sve_ld1(c, 3, 0, 1, 0, 1); expect_word("ld1h z3,p0/z,[x1]", last_word(c), 0xa4a0a023u);
    c->out.text_section.length = 0; S->emit_sve_st1(c, 3, 0, 1, 0, 1); expect_word("st1h z3,p0,[x1]", last_word(c), 0xe4a0e023u);
    /* Integer cmp used the 32-bit size bits for every element size (Sprint 316). */
    for (int e = 0; e < 4; e++) {
        c->out.text_section.length = 0; S->emit_sve_cmp(c, 0, 0, 4, 5, e, 1, 0, 0);
        expect_word("cmpgt size", last_word(c), 0x24058090u | ((uint32_t)e << 22));
        c->out.text_section.length = 0; S->emit_sve_cmp(c, 0, 0, 4, 5, e, 0, 0, 0);
        expect_word("cmpeq size", last_word(c), 0x2405a080u | ((uint32_t)e << 22));
    }
    expect_text(c, "pstr", S->emit_sve_pstr_asm, 1, 1, "str", "p1");
    expect_text(c, "pldr", S->emit_sve_pldr_asm, 2, 1, "ldr", "p2");
    zero_cc_buf_free(&c->out.text_section);
    free(c);
    if (failures) { printf("SVE predicate spill tests FAILED: %d\n", failures); return 1; }
    printf("All SVE predicate spill tests passed!\n");
    return 0;
}
