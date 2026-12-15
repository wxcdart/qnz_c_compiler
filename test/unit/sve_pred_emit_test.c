/* SVE predicate-register encoding test (Sprint 313).
 *
 * The aarch64 SVE emitters take a destination predicate (pd) and a governing
 * predicate (pg) but used to ignore both and hardcode P0 (cmp even hardcoded
 * P1 as governing predicate in the machine-code twin only). Both twins must now
 * place pd in bits 3:0 and pg in bits 12:10 of the word and print the same
 * predicate in the text twin. Each case emits with pd/pg = 0 and 1..7 and
 * checks the word differs from the P0 word by exactly the predicate bits. */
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

typedef void (*mc_fn)(ZeroCCCompiler *, int pd, int pg);
typedef void (*txt_fn)(ZeroCCCompiler *, int pd, int pg, FILE *);

static ZeroCCBackendSVE *S;

#define MC(name, call) static void name(ZeroCCCompiler *c, int pd, int pg) { (void)pd; (void)pg; call; }
#define TX(name, call) static void name(ZeroCCCompiler *c, int pd, int pg, FILE *f) { (void)pd; (void)pg; call; }

MC(mc_ptrue,  S->emit_sve_ptrue(c, pd, 2, 31))
MC(mc_pfalse, S->emit_sve_pfalse(c, pd))
MC(mc_while,  S->emit_sve_whilelt(c, pd, 2, 0, 2, 1, 2))
MC(mc_whilele, S->emit_sve_whilelt(c, pd, 2, 1, 2, 1, 2))
MC(mc_ld1,    S->emit_sve_ld1(c, 3, pg, 1, 0, 2))
MC(mc_ld1o,   S->emit_sve_ld1(c, 3, pg, 1, 2, 2))
MC(mc_st1,    S->emit_sve_st1(c, 3, pg, 1, 0, 2))
MC(mc_add,    S->emit_sve_add(c, 4, pg, 4, 5, 2, 0))
MC(mc_fadd,   S->emit_sve_add(c, 4, pg, 4, 5, 2, 1))
MC(mc_cmp,    S->emit_sve_cmp(c, pd, pg, 4, 5, 2, 1, 0, 0))
MC(mc_cmphi,  S->emit_sve_cmp(c, pd, pg, 4, 5, 2, 1, 0, 1))
MC(mc_cmpeq,  S->emit_sve_cmp(c, pd, pg, 4, 5, 2, 0, 0, 0))
MC(mc_fcmp,   S->emit_sve_cmp(c, pd, pg, 4, 5, 3, 1, 1, 0))
MC(mc_addv,   S->emit_sve_addv(c, 4, pg, 5, 2, 0, 1))
MC(mc_bic,    S->emit_sve_bic(c, 4, pg, 4, 5, 2, 1))
MC(mc_sel,    S->emit_sve_sel(c, 4, pg, 5, 6, 2))
MC(mc_umaxv,  S->emit_sve_red(c, 4, pg, 5, 2, 2))
MC(mc_faddv,  S->emit_sve_addv(c, 4, pg, 5, 3, 1, 0))
TX(tx_ptrue,  S->emit_sve_ptrue_asm(c, pd, 2, 31, f))
TX(tx_pfalse, S->emit_sve_pfalse_asm(c, pd, f))
TX(tx_while,  S->emit_sve_whilelt_asm(c, pd, 2, 0, 2, 1, 2, f))
TX(tx_ld1,    S->emit_sve_ld1_asm(c, 3, pg, 1, 0, 2, f))
TX(tx_st1,    S->emit_sve_st1_asm(c, 3, pg, 1, 0, 2, f))
TX(tx_add,    S->emit_sve_add_asm(c, 4, pg, 4, 5, 2, 0, f))
TX(tx_cmp,    S->emit_sve_cmp_asm(c, pd, pg, 4, 5, 2, 1, 0, 0, f))
TX(tx_bic,    S->emit_sve_bic_asm(c, 4, pg, 4, 5, 2, 1, f))
TX(tx_sel,    S->emit_sve_sel_asm(c, 4, pg, 5, 6, 2, f))
TX(tx_umaxv,  S->emit_sve_red_asm(c, 4, pg, 5, 2, 2, f))
TX(tx_addv,   S->emit_sve_addv_asm(c, 4, pg, 5, 2, 0, 1, f))

static uint32_t word(ZeroCCCompiler *c, mc_fn fn, int pd, int pg) {
    c->out.text_section.length = 0;
    fn(c, pd, pg);
    return last_word(c);
}

/* is_pd: vary pd (bits 3:0); else vary pg (bits 12:10). */
static void check_word(ZeroCCCompiler *c, const char *name, mc_fn fn, int is_pd) {
    uint32_t w0 = word(c, fn, 0, 0);
    for (int k = 1; k <= 7; k++) {
        uint32_t w = word(c, fn, is_pd ? k : 0, is_pd ? 0 : k);
        uint32_t want = is_pd ? (uint32_t)k : (uint32_t)k << 10;
        if ((w ^ w0) != want) {
            printf("  FAIL %s %s=%d: word %08x vs P0 word %08x, want xor %08x\n", name, is_pd ? "pd" : "pg", k, w, w0, want);
            failures++;
            return;
        }
    }
    printf("  ok %s %s\n", name, is_pd ? "pd" : "pg");
}

static void check_text(const char *name, txt_fn fn, int is_pd, ZeroCCCompiler *c) {
    for (int k = 1; k <= 7; k++) {
        char buf[256] = {0};
        FILE *f = fmemopen(buf, sizeof buf - 1, "w");
        fn(c, is_pd ? k : 0, is_pd ? 0 : k, f);
        fclose(f);
        char want[8];
        snprintf(want, sizeof want, "p%d", k);
        if (!strstr(buf, want)) {
            printf("  FAIL %s text %s=%d: no %s in \"%s\"\n", name, is_pd ? "pd" : "pg", k, want, buf);
            failures++;
            return;
        }
    }
    printf("  ok %s text %s\n", name, is_pd ? "pd" : "pg");
}

int main(void) {
    printf("Testing aarch64 SVE predicate encodings...\n");
    ZeroCCCompiler *c = calloc(1, sizeof(*c));
    if (!c) return 1;
    aarch64_init_asm_emission(&aarch64_backend);
    c->tgt.isa_backend = &aarch64_backend;
    S = aarch64_backend.sve;
    zero_cc_buf_init(&c->out.text_section, 256);
    check_word(c, "ptrue", mc_ptrue, 1);
    check_word(c, "pfalse", mc_pfalse, 1);
    check_word(c, "whilelt", mc_while, 1);
    check_word(c, "ld1", mc_ld1, 0);
    check_word(c, "ld1 offset", mc_ld1o, 0);
    check_word(c, "st1", mc_st1, 0);
    check_word(c, "add", mc_add, 0);
    check_word(c, "fadd", mc_fadd, 0);
    check_word(c, "cmpgt pd", mc_cmp, 1);
    check_word(c, "cmpgt pg", mc_cmp, 0);
    check_word(c, "cmpeq pg", mc_cmpeq, 0);
    check_word(c, "fcmgt pg", mc_fcmp, 0);
    check_word(c, "uaddv", mc_addv, 0);
    check_word(c, "faddv", mc_faddv, 0);
    check_word(c, "bic", mc_bic, 0);
    check_word(c, "sel", mc_sel, 0);
    check_word(c, "umaxv", mc_umaxv, 0);
    check_text("ptrue", tx_ptrue, 1, c);
    check_text("pfalse", tx_pfalse, 1, c);
    check_text("whilelt", tx_while, 1, c);
    check_text("ld1", tx_ld1, 0, c);
    check_text("st1", tx_st1, 0, c);
    check_text("add", tx_add, 0, c);
    check_text("cmp pd", tx_cmp, 1, c);
    check_text("cmp pg", tx_cmp, 0, c);
    check_text("addv", tx_addv, 0, c);
    check_text("bic", tx_bic, 0, c);
    check_text("sel", tx_sel, 0, c);
    check_text("umaxv", tx_umaxv, 0, c);
    /* The P0 forms are what the lowering emits today and must not change, except
     * cmp, whose machine-code twin used P1 as governing predicate. */
    if (word(c, mc_ld1, 0, 0) != 0xa540a023u) { printf("  FAIL ld1 P0 word %08x\n", word(c, mc_ld1, 0, 0)); failures++; }
    if (word(c, mc_cmp, 0, 0) != 0x24858090u) { printf("  FAIL cmpgt P0 word %08x\n", word(c, mc_cmp, 0, 0)); failures++; }
    if (word(c, mc_bic, 0, 1) != 0x049b04a4u) { printf("  FAIL bic word %08x\n", word(c, mc_bic, 0, 1)); failures++; }
    if (word(c, mc_sel, 0, 1) != 0x05a6c4a4u) { printf("  FAIL sel word %08x\n", word(c, mc_sel, 0, 1)); failures++; }
    if (word(c, mc_umaxv, 0, 1) != 0x048924a4u) { printf("  FAIL umaxv word %08x\n", word(c, mc_umaxv, 0, 1)); failures++; }
    if (word(c, mc_cmphi, 2, 1) != 0x24850492u) { printf("  FAIL cmphi word %08x\n", word(c, mc_cmphi, 2, 1)); failures++; }
    if (word(c, mc_whilele, 2, 0) != 0x25a20432u) { printf("  FAIL whilele word %08x\n", word(c, mc_whilele, 2, 0)); failures++; }
    zero_cc_buf_free(&c->out.text_section);
    free(c);
    if (failures) { printf("SVE predicate encoding tests FAILED: %d\n", failures); return 1; }
    printf("All SVE predicate encoding tests passed!\n");
    return 0;
}
