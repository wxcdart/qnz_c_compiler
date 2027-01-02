/* Text-asm trampoline stubs for capturing nested functions (Sprint 569).
 *
 * The machine-code twins (zero_cc_x86_emit_tramp_stub,
 * zero_cc_aarch64_emit_tramp_stub, zero_cc_riscv_emit_tramp_stub,
 * zero_cc_aarch32_emit_tramp_stub) emit raw bytes, which the -S path
 * cannot represent: nested bodies were defined under their plain name
 * while calls targeted the mangled __zf<idx>_<name>, and the
 * __zf<idx>_<name>_tramp stub symbol was never defined, so -S output
 * using a capturing nested function through a function pointer could
 * not link (15_nested_tramp known-text-gap on every cross target).
 *
 * This file is the text twin: one shared unit builder mirroring the
 * MC builders' entry/final geometry and frame layouts exactly
 * (including their treatment of nonlocal-goto pair params, which the
 * builders count in the user stream as well as adding ctx units -
 * pre-existing MC behavior, kept bug-compatible here), then a
 * per-ISA text emission of the same instruction sequence. The only
 * deliberate divergence is address materialization for the ctx
 * object, which uses the assembler's relocations (RIP-relative /
 * adrp+lo12 / lla / movw+movt) instead of the MC absolute reloc.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/tramp_stub.h"
#include "zero_cc/isa/tramp_plan.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/isa/x86/x86_tramp_pool.h"
#include "zero_cc/isa/aarch32/aarch32_internal.h"
#include "zero_cc/ir/addr_mat.h"
#include "zero_cc/isa/aarch64/a64_tramp_hfa.h"
#include "zero_cc/isa/riscv/rv64_tramp_record.h"

static void tramp_asm_emit_x86(ZeroCCCompiler *c, const ZeroCCFunction *nf,
                               const ZeroCCTrampPlan *p, FILE *out) {
    static const char *gpr_regs[6] = {"rdi", "rsi", "rdx", "rcx", "r8", "r9"};
    if (nf->tramp_pool_owner) {
        const char *name = nf->tramp_stub_name;
        for (int i = 0; i < ZC_X86_TRAMP_CAPACITY; ++i) {
            fprintf(out, ".L%s_pool_%d:\n\tmovq\t%s+%d(%%rip), %%r10\n\tjmp\t.L%s_pool_dispatch\n",
                    name, i, nf->tramp_ctx_name, i * ZC_X86_TRAMP_SLOT_BYTES, name);
            fprintf(out, "\t.fill\t%d-(.-.L%s_pool_%d),1,0x90\n", ZC_X86_TRAMP_ENTRY_BYTES, name, i);
        }
        fprintf(out, ".L%s_pool_dispatch:\n", name);
    }
    fprintf(out, "\tpushq\t%%rbp\n");
    fprintf(out, "\tmovq\t%%rsp, %%rbp\n");
    fprintf(out, "\tsubq\t$%zu, %%rsp\n", p->frame);
    for (int s = 0; s < 6; s++)
        fprintf(out, "\tmovq\t%%%s, %d(%%rbp)\n", gpr_regs[s], -8 * (s + 1));
    for (int x = 0; x < 8; x++)
        fprintf(out, "\tmovaps\t%%xmm%d, %d(%%rbp)\n", x, -64 - 16 * x);
    for (int m = 0; m < p->entry_stack_n; m++) {
        fprintf(out, "\tmovq\t%d(%%rbp), %%r11\n", 16 + 8 * m);
        fprintf(out, "\tmovq\t%%r11, %d(%%rbp)\n", -192 - 8 * m);
    }
    if (!nf->tramp_pool_owner) fprintf(out, "\tleaq\t%s(%%rip), %%r10\n", nf->tramp_ctx_name);
    for (int i = 0; i < p->n; i++) {
        const ZeroCCTrampUnit *a = &p->u[i];
        if (a->fin_slot < 0) continue;
        const char *base = a->src == 0 ? "%r10" : "%rbp";
        if (a->is_fp) {
            bool wide16 = a->src == 2 || (a->src == 0 && a->src_off % 16 == 0);
            fprintf(out, "\t%s\t%d(%s), %%xmm%d\n",
                    wide16 ? "movaps" : "movsd", a->src_off, base, a->fin_slot);
        } else {
            fprintf(out, "\tmovq\t%d(%s), %%%s\n", a->src_off, base,
                    gpr_regs[a->fin_slot]);
        }
    }
    for (int idx = p->fin_stack_n - 1; idx >= 0; idx--) {
        int i = 0;
        while (i < p->n && p->u[i].fin_stack != idx) i++;
        if (i == p->n) fprintf(out, "\tpushq\t$0\n");
        else {
            const ZeroCCTrampUnit *a = &p->u[i];
            fprintf(out, "\tpushq\t%d(%s)\n", a->src_off,
                    a->src == 0 ? "%r10" : "%rbp");
        }
    }
    fprintf(out, "\tcall\t%s\n", zero_cc_fn_emit_symbol(nf));
    fprintf(out, "\tleave\n");
    fprintf(out, "\tret\n");
    (void)c;
}

/* ldr/str reg, [x29, #-off]; past the LDUR/STUR range the address goes
 * through x11 (the MC twin uses x10, which is also its stack-unit
 * value register - the text twin keeps them distinct). */
static void tramp_asm_a64_frame(FILE *out, bool is_load, const char *reg,
                                int off) {
    if (off <= 256) {
        fprintf(out, "\t%s\t%s, [x29, #-%d]\n", is_load ? "ldr" : "str",
                reg, off);
    } else {
        fprintf(out, "\tsub\tx11, x29, #%d\n", off);
        fprintf(out, "\t%s\t%s, [x11]\n", is_load ? "ldr" : "str", reg);
    }
}

static void tramp_asm_emit_aarch64(ZeroCCCompiler *c,
                                   const ZeroCCFunction *nf,
                                   const ZeroCCTrampPlan *p, FILE *out) {
    char reg[8];
    fprintf(out, "\tstp\tx29, x30, [sp, #-16]!\n");
    fprintf(out, "\tmov\tx29, sp\n");
    fprintf(out, "\tsub\tsp, sp, #%zu\n", p->frame);
    for (int g = 0; g < 8; g++) {
        snprintf(reg, sizeof(reg), "x%d", g);
        tramp_asm_a64_frame(out, false, reg, p->entry_gpr_off + 8 * g);
    }
    for (int f = 0; f < 8; f++) {
        snprintf(reg, sizeof(reg), "q%d", f);
        tramp_asm_a64_frame(out, false, reg, p->entry_fp_off + 16 * f);
    }
    for (int s = 0; s < p->entry_stack_n; s++) {
        fprintf(out, "\tldr\tx10, [x29, #%d]\n", 16 + 8 * s);
        tramp_asm_a64_frame(out, false, "x10", p->entry_st_off + 8 * s);
    }
    for (size_t ui = 0; ui + nf->nested_captured_count < nf->param_count; ui++) {
        const ZcA64TrampHfa *h = &p->hfa[ui];
        if (!h->lanes) continue;
        fprintf(out, "\tsub\tx11, x29, #%d\n", h->top);
        if (h->reg >= 0) {
            char cls = h->lane_bytes == 2 ? 'h' : h->lane_bytes == 4 ? 's'
                     : h->lane_bytes == 8 ? 'd' : 'q';
            for (unsigned l = 0; l < h->lanes; l++)
                fprintf(out, "\tstr\t%c%d, [x11, #%u]\n", cls,
                        h->reg + (int)l, l * h->lane_bytes);
        } else {
            for (unsigned w = 0; w < h->words; w++) {
                fprintf(out, "\tldr\tx10, [x29, #%u]\n",
                        16 + 8 * ((unsigned)h->stk + w));
                fprintf(out, "\tstr\tx10, [x11, #%u]\n", 8 * w);
            }
        }
    }
    fprintf(out, "\tadrp\tx9, %s\n", nf->tramp_ctx_name);
    fprintf(out, "\tadd\tx9, x9, :lo12:%s\n", nf->tramp_ctx_name);
    for (size_t ci = 0; ci < nf->nested_captured_count; ci++) {
        if (nf->nested_capture_byref[ci]) continue;
        const ZeroCCType *t = &nf->nested_capture_types[ci];
        if (!((t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) &&
              !zero_cc_type_is_vector(t) && t->size > 16))
            continue;
        int words = (int)((t->size + 7) / 8);
        for (int w = 0; w < words; w++) {
            fprintf(out, "\tldr\tx10, [x9, #%d]\n", (int)(32 * ci) + 8 * w);
            tramp_asm_a64_frame(out, false, "x10",
                                p->entry_st_off + 8 * p->entry_stack_n +
                                32 * (int)ci + 8 * w);
        }
    }
    for (int i = 0; i < p->n; i++) {
        const ZeroCCTrampUnit *a = &p->u[i];
        if (a->fin_slot < 0) continue;
        snprintf(reg, sizeof(reg), "%c%d", !a->is_fp ? 'x' : a->f32 ? 's' : a->src == 2 ? 'q' : 'd', a->fin_slot);
        if (a->src == 0) {
            fprintf(out, "\tldr\t%s, [x9, #%d]\n", reg, a->src_off);
        } else if (a->src == 5) {
            fprintf(out, "\tsub\tx10, x29, #%d\n", a->src_off);
            fprintf(out, "\tmov\t%s, x10\n", reg);
        } else {
            tramp_asm_a64_frame(out, true, reg, a->src_off);
        }
    }
    for (int idx = p->fin_stack_n - 1; idx >= 0; idx--)
        for (int i = 0; i < p->n; i++) {
            const ZeroCCTrampUnit *a = &p->u[i];
            if (a->fin_stack != idx) continue;
            const char *tmp = a->is_fp ? (a->f32 ? "s9" : "d9") : "x10";
            if (a->src == 0) {
                fprintf(out, "\tldr\t%s, [x9, #%d]\n", tmp, a->src_off);
            } else if (a->src == 5) {
                fprintf(out, "\tsub\tx10, x29, #%d\n", a->src_off);
            } else if (a->src != 6) { /* 6: alignment pad */
                tramp_asm_a64_frame(out, true, tmp, a->src_off);
            }
            fprintf(out, "\tstr\t%s, [sp, #-8]!\n", a->is_fp ? "d9" : "x10");
        }
    fprintf(out, "\tbl\t%s\n", zero_cc_fn_emit_symbol(nf));
    fprintf(out, "\tmov\tsp, x29\n");
    fprintf(out, "\tldp\tx29, x30, [sp], #16\n");
    fprintf(out, "\tret\n");
    (void)c;
}

static void tramp_asm_emit_riscv(ZeroCCCompiler *c,
                                 const ZeroCCFunction *nf,
                                 const ZeroCCTrampPlan *p, FILE *out) {
    bool is_32 = c->tgt.isa == ISA_RISCV32;
    const char *lw = is_32 ? "lw" : "ld";
    const char *sw = is_32 ? "sw" : "sd";
    fprintf(out, "\taddi\tsp, sp, -16\n");
    fprintf(out, "\t%s\tra, 8(sp)\n", sw);
    fprintf(out, "\t%s\ts0, 0(sp)\n", sw);
    fprintf(out, "\tmv\ts0, sp\n");
    fprintf(out, "\taddi\tsp, sp, -%zu\n", p->frame);
    for (int g = 0; g < 8; g++)
        fprintf(out, "\t%s\ta%d, %d(s0)\n", sw, g,
                -(p->entry_gpr_off + p->word * g));
    for (int f = 0; f < 8 && zc_hard_float(c); f++)
        fprintf(out, "\tfsd\tfa%d, %d(s0)\n", f,
                -(p->entry_fp_off + 16 * f));
    for (int s = 0; s < p->entry_stack_n; s++) {
        fprintf(out, "\t%s\tt1, %d(s0)\n", lw, 16 + p->word * s);
        fprintf(out, "\t%s\tt1, %d(s0)\n", sw,
                -(p->entry_st_off + p->word * s));
    }
    for (int i = 0; i < p->rv_img.n; i++) { /* rebuild FP-register records */
        int size = p->rv_img.copy[i].size;
        fprintf(out, "\tld\tt1, %d(s0)\n", -p->rv_img.copy[i].src);
        fprintf(out, "\ts%c\tt1, %d(s0)\n", size == 8 ? 'd' : size == 4 ? 'w' : size == 2 ? 'h' : 'b',
                -p->rv_img.copy[i].dst);
    }
    fprintf(out, "\tlla\tt0, %s\n", nf->tramp_ctx_name);
    for (size_t ci = 0; ci < nf->nested_captured_count; ci++) {
        if (nf->nested_capture_byref[ci]) continue;
        const ZeroCCType *t = &nf->nested_capture_types[ci];
        if (!((t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) &&
              !zero_cc_type_is_vector(t) && t->size > (size_t)(is_32 ? 8 : 16)))
            continue;
        int words = (int)((t->size + (size_t)(p->word - 1)) / (size_t)p->word);
        for (int w = 0; w < words; w++) {
            fprintf(out, "\t%s\tt1, %d(t0)\n", lw, (int)(32 * ci) + p->word * w);
            fprintf(out, "\t%s\tt1, %d(s0)\n", sw,
                    -(p->entry_st_off + p->word * p->entry_stack_n +
                      32 * (int)ci + p->word * w));
        }
    }
    for (int i = 0; i < p->n; i++) {
        const ZeroCCTrampUnit *a = &p->u[i];
        if (a->fin_slot < 0) continue;
        if (a->is_fp) {
            if (a->src == 0)
                fprintf(out, "\tfld\tfa%d, %d(t0)\n", a->fin_slot, a->src_off);
            else
                fprintf(out, "\t%s\tfa%d, %d(s0)\n", a->f32 ? "flw" : "fld", a->fin_slot, -a->src_off);
        } else if (a->src == 0) {
            fprintf(out, "\t%s\ta%d, %d(t0)\n", lw, a->fin_slot, a->src_off);
        } else if (a->src == 5) {
            fprintf(out, "\tli\tt5, %d\n", -a->src_off);
            fprintf(out, "\tadd\ta%d, s0, t5\n", a->fin_slot);
        } else {
            fprintf(out, "\t%s\ta%d, %d(s0)\n", lw, a->fin_slot, -a->src_off);
        }
    }
    for (int idx = p->fin_stack_n - 1; idx >= 0; idx--)
        for (int i = 0; i < p->n; i++) {
            const ZeroCCTrampUnit *a = &p->u[i];
            if (a->fin_stack != idx) continue;
            if (a->is_fp) {
                if (a->src == 0)
                    fprintf(out, "\tfld\tft8, %d(t0)\n", a->src_off);
                else
                    fprintf(out, "\t%s\tft8, %d(s0)\n", a->f32 ? "flw" : "fld", -a->src_off);
                fprintf(out, "\taddi\tsp, sp, -8\n");
                fprintf(out, "\tfsd\tft8, 0(sp)\n");
            } else {
                if (a->src == 6) {
                    fprintf(out, "\tmv\tt1, zero\n");
                } else if (a->src == 0) {
                    fprintf(out, "\t%s\tt1, %d(t0)\n", lw, a->src_off);
                } else if (a->src == 5) {
                    fprintf(out, "\tli\tt1, %d\n", -a->src_off);
                    fprintf(out, "\tadd\tt1, s0, t1\n");
                } else {
                    fprintf(out, "\t%s\tt1, %d(s0)\n", lw, -a->src_off);
                }
                fprintf(out, "\taddi\tsp, sp, -%d\n", p->word);
                fprintf(out, "\t%s\tt1, 0(sp)\n", sw);
            }
        }
    fprintf(out, "\tcall\t%s\n", zero_cc_fn_emit_symbol(nf));
    fprintf(out, "\tmv\tsp, s0\n");
    fprintf(out, "\t%s\tra, 8(sp)\n", lw);
    fprintf(out, "\t%s\ts0, 0(sp)\n", lw);
    fprintf(out, "\taddi\tsp, sp, 16\n");
    fprintf(out, "\tret\n");
}

static void tramp_asm_emit_aarch32(ZeroCCCompiler *c,
                                   const ZeroCCFunction *nf,
                                   const ZeroCCTrampPlan *p, FILE *out) {
    fprintf(out, "\tpush\t{r11, lr}\n");
    fprintf(out, "\tadd\tr11, sp, #0\n");
    if (arm32_encode_imm((int64_t)p->frame) != 0xFFFFFFFFu) {
        fprintf(out, "\tsub\tsp, sp, #%zu\n", p->frame);
    } else {
        fprintf(out, "\tmovw\tr12, #%zu\n", p->frame & 0xFFFFu);
        fprintf(out, "\tmovt\tr12, #%zu\n", (p->frame >> 16) & 0xFFFFu);
        fprintf(out, "\tsub\tsp, sp, r12\n");
    }
    for (int g = 0; g < 4; g++)
        fprintf(out, "\tstr\tr%d, [r11, #-%d]\n", g, p->entry_gpr_off + 4 * g);
    for (int f = 0; f < 8 && zc_hard_float(c); f++)
        fprintf(out, "\tfstd\td%d, [r11, #-%d]\n", f, p->entry_fp_off + 8 * f);
    for (int s = 0; s < p->entry_stack_n; s++) {
        fprintf(out, "\tldr\tr12, [r11, #%d]\n", 8 + 4 * s);
        fprintf(out, "\tstr\tr12, [r11, #-%d]\n", p->entry_st_off + 4 * s);
    }
    if (c->opts.pic_mode) {
        if (c->tgt.is_thumb) fprintf(out, "\tpush\t{r3}\n");
        zc_arm_emit_pic_pool_asm(c, out, c->tgt.is_thumb ? "r3" : "lr",
                                 nf->tramp_ctx_name, false);
        if (c->tgt.is_thumb) fprintf(out, "\tmov\tlr, r3\n\tpop\t{r3}\n");
    } else {
        fprintf(out, "\tmovw\tlr, #:lower16:%s\n", nf->tramp_ctx_name);
        fprintf(out, "\tmovt\tlr, #:upper16:%s\n", nf->tramp_ctx_name);
    }
    for (size_t ci = 0; ci < nf->nested_captured_count; ci++) {
        if (nf->nested_capture_byref[ci]) continue;
        const ZeroCCType *t = &nf->nested_capture_types[ci];
        if (!((t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) &&
              !zero_cc_type_is_vector(t) && t->size > 8))
            continue;
        int words = (int)((t->size + 3) / 4);
        for (int w = 0; w < words; w++) {
            fprintf(out, "\tldr\tr12, [lr, #%d]\n", (int)(32 * ci) + 4 * w);
            fprintf(out, "\tstr\tr12, [r11, #-%d]\n",
                    p->entry_st_off + 4 * p->entry_stack_n +
                    32 * (int)ci + 4 * w);
        }
    }
    for (int i = 0; i < p->n; i++) {
        const ZeroCCTrampUnit *a = &p->u[i];
        if (a->fin_slot < 0) continue;
        if (a->word && a->is_fp) {
            if (a->src == 0)
                fprintf(out, "\tflds\ts%d, [lr, #%d]\n", a->fin_slot, a->src_off);
            else
                fprintf(out, "\tflds\ts%d, [r11, #-%d]\n", a->fin_slot, a->src_off);
        } else if (a->is_fp) {
            if (a->src == 0)
                fprintf(out, "\tfldd\td%d, [lr, #%d]\n", a->fin_slot, a->src_off);
            else
                fprintf(out, "\tfldd\td%d, [r11, #-%d]\n", a->fin_slot, a->src_off);
        } else if (a->src == 0) {
            fprintf(out, "\tldr\tr%d, [lr, #%d]\n", a->fin_slot, a->src_off);
        } else if (a->src == 5) {
            if (arm32_encode_imm(a->src_off) != 0xFFFFFFFFu) {
                fprintf(out, "\tsub\tr%d, r11, #%d\n", a->fin_slot, a->src_off);
            } else {
                fprintf(out, "\tmovw\tr%d, #%d\n", a->fin_slot,
                        (int)((uint32_t)(-a->src_off) & 0xFFFFu));
                fprintf(out, "\tmovt\tr%d, #%d\n", a->fin_slot,
                        (int)(((uint32_t)(-a->src_off) >> 16) & 0xFFFFu));
                fprintf(out, "\tadd\tr%d, r11, r%d\n", a->fin_slot, a->fin_slot);
            }
        } else {
            fprintf(out, "\tldr\tr%d, [r11, #-%d]\n", a->fin_slot, a->src_off);
        }
    }
    for (int idx = p->fin_stack_n - 1; idx >= 0; idx--)
        for (int i = 0; i < p->n; i++) {
            const ZeroCCTrampUnit *a = &p->u[i];
            if (a->fin_stack != idx) continue;
            if (a->word) {
                if (a->src == 6)
                    fprintf(out, "\tmov\tr12, #0\n");
                else if (a->src == 0)
                    fprintf(out, "\tldr\tr12, [lr, #%d]\n", a->src_off);
                else
                    fprintf(out, "\tldr\tr12, [r11, #-%d]\n", a->src_off);
                fprintf(out, "\tsub\tsp, sp, #4\n");
                fprintf(out, "\tstr\tr12, [sp, #0]\n");
            } else if (a->is_fp) {
                if (a->src == 0)
                    fprintf(out, "\tfldd\td7, [lr, #%d]\n", a->src_off);
                else
                    fprintf(out, "\tfldd\td7, [r11, #-%d]\n", a->src_off);
                fprintf(out, "\tsub\tsp, sp, #8\n");
                fprintf(out, "\tfstd\td7, [sp, #0]\n");
            } else {
                if (a->src == 0) {
                    fprintf(out, "\tldr\tr12, [lr, #%d]\n", a->src_off);
                } else if (a->src == 5) {
                    if (arm32_encode_imm(a->src_off) != 0xFFFFFFFFu) {
                        fprintf(out, "\tsub\tr12, r11, #%d\n", a->src_off);
                    } else {
                        fprintf(out, "\tmovw\tr12, #%d\n",
                                (int)((uint32_t)(-a->src_off) & 0xFFFFu));
                        fprintf(out, "\tmovt\tr12, #%d\n",
                                (int)(((uint32_t)(-a->src_off) >> 16) & 0xFFFFu));
                        fprintf(out, "\tadd\tr12, r11, r12\n");
                    }
                } else {
                    fprintf(out, "\tldr\tr12, [r11, #-%d]\n", a->src_off);
                }
                fprintf(out, "\tsub\tsp, sp, #4\n");
                fprintf(out, "\tstr\tr12, [sp, #0]\n");
            }
        }
    fprintf(out, "\tbl\t%s\n", zero_cc_fn_emit_symbol(nf));
    fprintf(out, "\tadd\tsp, r11, #0\n");
    fprintf(out, "\tpop\t{r11, lr}\n");
    fprintf(out, "\tbx\tlr\n");
    (void)c;
}

void zero_cc_emit_tramp_stub_asm(ZeroCCCompiler *c,
                                 const ZeroCCFunction *nf) {
    ZeroCCTrampPlan p;
    if (!nf->has_variadic_chain && !zc_tramp_build_plan(c, nf, &p)) return;
    /* Text references bypass machine relocations and IR, so IPO must
     * keep this local object even when the stub has no C address use. */
    ZeroCCGlobalVar *ctx = find_global_var(c, nf->tramp_ctx_name);
    if (ctx) ctx->asm_referenced = true;
    FILE *out = c->asm_st.out ? c->asm_st.out : stdout;
    if (nf->tramp_pool_owner)
        fprintf(out, "\t.pushsection .note.GNU-stack,\"\",@progbits\n\t.popsection\n");
    /* Trampoline stubs are TU-local symbols matching raw ELF STB_LOCAL. */
    if (c->tgt.isa == ISA_AARCH32 && c->tgt.is_thumb)
        fprintf(out, "\t.thumb_func\n");
    fprintf(out, "%s:\n", nf->tramp_stub_name);
    if (nf->has_variadic_chain) {
        if (c->tgt.isa == ISA_AARCH32 && c->opts.pic_mode) {
            if (c->tgt.is_thumb) fprintf(out, "\tpush\t{r3}\n");
            zc_arm_emit_pic_pool_asm(c, out, c->tgt.is_thumb ? "r3" : "ip",
                                     nf->tramp_ctx_name, false);
            if (c->tgt.is_thumb) fprintf(out, "\tmov\tip, r3\n\tpop\t{r3}\n");
            fprintf(out, "\tb\t%s\n", zero_cc_fn_emit_symbol(nf));
        } else if (c->tgt.isa == ISA_AARCH32)
            fprintf(out, "\tmovw\tip, #:lower16:%s\n\tmovt\tip, #:upper16:%s\n\tb\t%s\n",
                    nf->tramp_ctx_name, nf->tramp_ctx_name, zero_cc_fn_emit_symbol(nf));
        else
            fprintf(out, "\tlla\tt2, %s\n\ttail\t%s\n", nf->tramp_ctx_name, zero_cc_fn_emit_symbol(nf));
        return;
    }
    switch (c->tgt.isa) {
    case ISA_X86_64:  tramp_asm_emit_x86(c, nf, &p, out); break;
    case ISA_AARCH64: tramp_asm_emit_aarch64(c, nf, &p, out); break;
    case ISA_RISCV64:
    case ISA_RISCV32: tramp_asm_emit_riscv(c, nf, &p, out); break;
    case ISA_AARCH32: tramp_asm_emit_aarch32(c, nf, &p, out); break;
    default: break;
    }
    fflush(out);
}
