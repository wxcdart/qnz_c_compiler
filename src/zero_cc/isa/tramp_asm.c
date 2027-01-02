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
#include "zero_cc/types/global_vars.h"
#include "zero_cc/isa/x86/x86_tramp_pool.h"
#include "zero_cc/isa/aarch32/aarch32_internal.h"
#include "zero_cc/isa/aarch64/a64_tramp_hfa.h"
#include "zero_cc/isa/riscv/rv64_tramp_record.h"

typedef struct {
    ZeroCCTrampUnit u[ZERO_CC_TRAMP_MAX_UNITS];
    int n;
    int entry_stack_n;
    int fin_stack_n;
    int copy_words;
    size_t frame;
    int word;       /* GPR unit size in bytes */
    int gpr_cap;    /* entry/final GPR argument registers */
    int entry_gpr_off;
    int entry_fp_off;
    int entry_st_off;
    int fp_stride;  /* entry FP save slot stride */
    ZcA64TrampHfa hfa[ZERO_CC_TRAMP_MAX_UNITS]; /* per user param */
    ZcRvTrampImage rv_img;
} ZeroCCTrampAsmPlan;

static int tramp_asm_slots(ZeroCCCompiler *c, const ZeroCCType *t) {
    if (c->tgt.isa == ISA_X86_64) return zc_x86_tramp_units(t);
    return zero_cc_tramp_unit_slots_isa(t, c->tgt.isa);
}

/* Build the final unit list. Returns false on unit overflow (the MC
 * builders likewise emit nothing then, leaving the stub undefined). */
static bool tramp_asm_build(ZeroCCCompiler *c, const ZeroCCFunction *nf,
                            ZeroCCTrampAsmPlan *p) {
    memset(p, 0, sizeof(*p));
    size_t C = nf->nested_captured_count;
    size_t U = nf->param_count - C;
    bool is_x86 = c->tgt.isa == ISA_X86_64;
    bool ext80 = is_x86 && c->opts.ext80_long_double && !nf->is_ms_abi;
    bool is_32 = c->tgt.isa == ISA_AARCH32 || c->tgt.isa == ISA_RISCV32;
    bool has_sret = is_x86 && (ext80 ? zero_cc_abi_type_uses_sret_var(c, &nf->return_type, false, nf->is_variadic)
                                  : nf->ret_struct_sz > 16 ||
                                    (!nf->is_ms_abi && zc_abi_sysv_unaligned_record(c, &nf->return_type)));
    has_sret = has_sret || zc_tramp_ilp32_sret(c, nf);
    p->word = is_32 ? 4 : 8;
    p->gpr_cap = is_x86 ? 6 : (c->tgt.isa == ISA_AARCH32 ? 4 : 8);
    if (c->tgt.isa == ISA_AARCH64) {
        p->entry_gpr_off = 8; p->entry_fp_off = 80; p->entry_st_off = 208;
        p->fp_stride = 16;
    } else if (c->tgt.isa == ISA_AARCH32) {
        p->entry_gpr_off = 4; p->entry_fp_off = 24; p->entry_st_off = 88;
        p->fp_stride = 8;
    } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
        p->entry_gpr_off = p->word;
        p->entry_fp_off = zero_cc_riscv_tramp_fp_save_offset(p->word);
        p->entry_st_off = p->entry_fp_off + 8 * 16;
        p->fp_stride = 16;
    } else {   /* x86-64: src_off values are rbp-relative (negative) */
        p->entry_gpr_off = 8; p->entry_fp_off = 64; p->entry_st_off = 192;
        p->fp_stride = 16;
    }

    ZeroCCTrampPlan32 gp;
    bool have_plan = c->tgt.isa == ISA_AARCH32 &&
        zero_cc_tramp_a32_group_build(nf, has_sret, p->entry_gpr_off,
                                      p->entry_fp_off, p->entry_st_off, &gp);
    if (c->tgt.isa == ISA_RISCV32)
        have_plan = zc_tramp_rv32_build(nf, has_sret, p->entry_gpr_off,
                                      p->entry_fp_off, p->entry_st_off, &gp);
    if (have_plan) {
        memcpy(p->u, gp.u, (size_t)gp.n * sizeof(*p->u));
        p->n = gp.n;
        p->entry_stack_n = gp.entry_stack_n;
        p->fin_stack_n = gp.fin_stack_n;
        p->frame = zc_tramp_pre_push_frame((size_t)p->entry_st_off +
                     4 * (size_t)gp.entry_stack_n, 4 * gp.fin_stack_n,
                     c->tgt.isa == ISA_AARCH32 ? 8 : 16);
        return true;
    }

    /* Pass 1: entry geometry of the user call's units. */
    bool ue_isfp[ZERO_CC_TRAMP_MAX_UNITS];
    int ue_reg[ZERO_CC_TRAMP_MAX_UNITS];
    int ue_stk[ZERO_CC_TRAMP_MAX_UNITS];
    bool ue_f32[ZERO_CC_TRAMP_MAX_UNITS] = {0};
    bool ue_hi4[ZERO_CC_TRAMP_MAX_UNITS] = {0};
    int ue_n = 0, e_gpr = has_sret ? 1 : 0, e_fp = 0, e_shared = 0;
    int ue_img[ZERO_CC_TRAMP_MAX_UNITS] = {0};
    int ue_cnt[ZERO_CC_TRAMP_MAX_UNITS] = {0}; /* x86 record/vector entry units */
    if (U > ZERO_CC_TRAMP_MAX_UNITS) return false;
    for (size_t ui = 0; ui < U && ue_n < ZERO_CC_TRAMP_MAX_UNITS; ui++) {
        const ZeroCCType *t = &nf->param_types[C + ui];
        if (c->tgt.isa == ISA_AARCH64 &&
            zc_a64_tramp_hfa_entry(c, nf, t, &e_fp, &e_shared, &p->hfa[ui])) continue;
        int memory_words = zc_tramp_memory_words(c, nf, t, ext80);
        if (is_x86 && !memory_words && zc_sysv_value_words(c, nf->is_ms_abi, t)) {
            ZcSysvSlot s[ZERO_CC_TRAMP_MAX_UNITS];
            int cnt = zc_sysv_place_value(c, nf->is_ms_abi, t, &e_gpr, &e_fp, &e_shared,
                                         s, ZERO_CC_TRAMP_MAX_UNITS - ue_n);
            if (cnt < 0) return false;
            ue_cnt[ui] = cnt;
            for (int w = 0; w < cnt; w++, ue_n++) {
                ue_isfp[ue_n] = s[w].fp;
                ue_reg[ue_n] = s[w].reg;
                ue_stk[ue_n] = s[w].stk;
            }
            continue;
        }
        int slots = memory_words ? memory_words : tramp_asm_slots(c, t);
        bool isfp = !memory_words && zc_tramp_param_is_fp(c, nf, t);
        int top = zc_rv_tramp_record(c, t, p->entry_gpr_off, p->entry_fp_off, &e_gpr, &e_fp,
                                     &p->rv_img);
        if (top) {
            for (int w = 0; w < slots && ue_n < ZERO_CC_TRAMP_MAX_UNITS; w++) {
                ue_isfp[ue_n] = false;
                ue_img[ue_n++] = top - 8 * w;
            }
            continue;
        }
        bool half = t->is_half || t->is_bf16;
        if ((c->tgt.isa == ISA_RISCV64 || (c->tgt.isa == ISA_RISCV32 && half)) && isfp &&
            slots == 1 && e_fp >= 8 && e_gpr < 8 &&
            ue_n < ZERO_CC_TRAMP_MAX_UNITS) { /* named float or half past fa7: a GPR */
            ue_isfp[ue_n] = false;
            ue_stk[ue_n] = -1;
            ue_reg[ue_n++] = e_gpr++;
            continue;
        }
        if (c->tgt.isa == ISA_RISCV64 && isfp && t->is_complex && t->tag == TYPE_DOUBLE &&
            !t->is_long_double && e_fp + 2 > 8 && ue_n + 2 <= ZERO_CC_TRAMP_MAX_UNITS) {
            for (int w = 0; w < 2; w++) {
                ue_isfp[ue_n] = false;
                if (e_gpr < 8) { ue_reg[ue_n] = e_gpr++; ue_stk[ue_n] = -1; }
                else           { ue_reg[ue_n] = -1;      ue_stk[ue_n] = e_shared++; }
                ue_n++;
            }
            continue;
        }
        if (c->tgt.isa == ISA_RISCV64 && isfp && zc_tramp_is_f32_cx(t) && e_fp + 2 > 8 &&
            ue_n + 2 <= ZERO_CC_TRAMP_MAX_UNITS) {
            int reg = e_gpr < 8 ? e_gpr++ : -1;
            int stk = reg < 0 ? e_shared++ : -1;
            for (int w = 0; w < 2; w++) {
                ue_isfp[ue_n] = false;
                ue_reg[ue_n] = reg;
                ue_stk[ue_n] = stk;
                ue_f32[ue_n] = true;
                ue_hi4[ue_n] = (w == 1);
                ue_n++;
            }
            continue;
        }
        if (c->tgt.isa == ISA_RISCV32 && isfp && zc_tramp_is_f32_cx(t) && e_fp + 2 > 8 &&
            ue_n + 2 <= ZERO_CC_TRAMP_MAX_UNITS) {
            for (int w = 0; w < 2; w++) {
                ue_isfp[ue_n] = false;
                if (e_gpr < 8) { ue_reg[ue_n] = e_gpr++; ue_stk[ue_n] = -1; }
                else           { ue_reg[ue_n] = -1;      ue_stk[ue_n] = e_shared++; }
                ue_n++;
            }
            continue;
        }
        if (c->tgt.isa == ISA_RISCV32 && isfp && t->is_complex && t->tag == TYPE_DOUBLE &&
            !t->is_long_double && e_fp + 2 > 8 && ue_n < ZERO_CC_TRAMP_MAX_UNITS) {
            ue_isfp[ue_n] = false;
            if (e_gpr < 8) { ue_reg[ue_n] = e_gpr++; ue_stk[ue_n] = -1; }
            else           { ue_reg[ue_n] = -1;      ue_stk[ue_n] = e_shared++; }
            ue_n++;
            continue;
        }
        if (c->tgt.isa == ISA_AARCH64) {
            a64_tramp_entry_pair(&e_gpr, &e_shared, t);
            if (isfp && t->is_complex && t->tag == TYPE_DOUBLE && !t->is_long_double && e_fp == 7)
                e_fp = 8;
            if (isfp && zc_tramp_is_f32_cx(t) && e_fp + 2 > 8 &&
                ue_n + 2 <= ZERO_CC_TRAMP_MAX_UNITS) {
                e_fp = 8;
                int stk = e_shared++;
                for (int w = 0; w < 2; w++) {
                    ue_isfp[ue_n] = true;
                    ue_reg[ue_n] = -1;
                    ue_stk[ue_n] = stk;
                    ue_f32[ue_n] = true;
                    ue_hi4[ue_n] = (w == 1);
                    ue_n++;
                }
                continue;
            }
            if (isfp && zc_tramp_is_quad_cx(t) && e_fp + 2 > 8 &&
                ue_n + 4 <= ZERO_CC_TRAMP_MAX_UNITS) {
                e_fp = 8;
                e_shared += e_shared & 1;
                for (int w = 0; w < 4; w++) {
                    ue_isfp[ue_n] = false;
                    ue_reg[ue_n] = -1;
                    ue_stk[ue_n] = e_shared++;
                    ue_n++;
                }
                continue;
            }
            if (isfp && zc_tramp_is_quad_scalar(t) && e_fp >= 8 &&
                ue_n + 2 <= ZERO_CC_TRAMP_MAX_UNITS) {
                e_shared += e_shared & 1;
                for (int w = 0; w < 2; w++) {
                    ue_isfp[ue_n] = false;
                    ue_reg[ue_n] = -1;
                    ue_stk[ue_n] = e_shared++;
                    ue_n++;
                }
                e_fp++;
                continue;
            }
        }
        if (c->tgt.isa == ISA_RISCV64 && !isfp && t->size == 16 && t->align == 16 && e_gpr >= 8)
            e_shared += e_shared & 1; /* 16-byte stack slot */
        if (zc_x87_tramp_stack_words(t, ext80)) e_shared = (e_shared + 1) & ~1;
        bool entry_mem = memory_words || zc_tramp_record_spills(c, nf, t, e_gpr, e_fp);
        if (entry_mem && is_x86 && t->align > 8) e_shared = (e_shared + 1) & ~1;
        for (int w = 0; w < slots && ue_n < ZERO_CC_TRAMP_MAX_UNITS; w++) {
            /* AArch32 advances its cursor per word below. */
            int sidx = entry_mem ? (isfp ? 8 : p->gpr_cap)
                     : (isfp ? e_fp : e_gpr) + (c->tgt.isa == ISA_AARCH32 ? 0 : w);
            int cap = isfp ? 8 : p->gpr_cap;
            ue_isfp[ue_n] = isfp;
            if (sidx < cap) { ue_reg[ue_n] = sidx; ue_stk[ue_n] = -1; }
            else            { ue_reg[ue_n] = -1;   ue_stk[ue_n] = e_shared++; }
            ue_n++;
            if (c->tgt.isa == ISA_AARCH32) {
                if (isfp) e_fp++; else e_gpr++;
            }
        }
        if (!entry_mem && c->tgt.isa != ISA_AARCH32) {
            if (isfp) e_fp += slots; else e_gpr += slots;
        }
    }
    p->entry_stack_n = e_shared;

    /* Pass 2: final units - sret, captures, goto pairs, user. */
    int n = 0, gpr_run = 0, fp_run = 0, decl_stack_run = 0;
    p->copy_words = 0;
    if (has_sret) {
        p->u[n].is_fp = false;
        p->u[n].fin_slot = gpr_run++;
        p->u[n].fin_stack = -1;
        p->u[n].src = 1;
        p->u[n].src_off = is_x86 ? -8 : p->entry_gpr_off;
        n++;
    }
    for (size_t ci = 0; ci < C; ci++) {
        if (nf->nested_capture_byref[ci]) {
            if (n >= ZERO_CC_TRAMP_MAX_UNITS) return false;
            p->u[n].is_fp = false;
            p->u[n].fin_slot = gpr_run < p->gpr_cap ? gpr_run++ : -1;
            p->u[n].fin_stack = p->u[n].fin_slot < 0 ? decl_stack_run++ : -1;
            p->u[n].src = 0;
            p->u[n].src_off = (int)(32 * ci);
            n++;
            continue;
        }
        const ZeroCCType *t = &nf->nested_capture_types[ci];
        int slots = tramp_asm_slots(c, t);
        bool isfp = zero_cc_tramp_unit_is_fp_isa(t, c->tgt.isa);
        bool big_struct = !is_x86 &&
            (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) &&
            !zero_cc_type_is_vector(t) && t->size > (size_t)(is_32 ? 8 : 16);
        int words = (int)((t->size + (size_t)(p->word - 1)) / (size_t)p->word);
        if (c->tgt.isa == ISA_AARCH64) {
            a64_tramp_even(p->u, &n, &gpr_run, &decl_stack_run, t);
            if (gpr_run == 7 && a64_tramp_pair(t)) gpr_run = 8;
        }
        bool cap_mem = zc_tramp_record_spills(c, nf, t, gpr_run, fp_run);
        if (cap_mem && is_x86 && t->align > 8) decl_stack_run = (decl_stack_run + 1) & ~1;
        for (int w = 0; w < slots; w++) {
            if (n >= ZERO_CC_TRAMP_MAX_UNITS) return false;
            p->u[n].is_fp = isfp;
            p->u[n].fin_slot = cap_mem ? -1 : isfp ? (fp_run < 8 ? fp_run++ : -1)
                                    : (gpr_run < p->gpr_cap ? gpr_run++ : -1);
            p->u[n].fin_stack = p->u[n].fin_slot < 0 ? decl_stack_run++ : -1;
            if (big_struct) {
                if (w == 0) {
                    p->u[n].src = 5;
                    p->u[n].src_off = p->entry_st_off +
                                      p->word * p->entry_stack_n + 32 * (int)ci;
                    p->copy_words += words;
                }
            } else {
                p->u[n].src = 0;
                p->u[n].src_off = (int)(32 * ci) + p->word * w;
            }
            n++;
        }
    }
    for (int pi = 0; pi < nf->goto_pair_count; pi++) {
        for (int w = 0; w < 2; w++) {
            if (n >= ZERO_CC_TRAMP_MAX_UNITS) return false;
            p->u[n].is_fp = false;
            p->u[n].fin_slot = gpr_run < p->gpr_cap ? gpr_run++ : -1;
            p->u[n].fin_stack = p->u[n].fin_slot < 0 ? decl_stack_run++ : -1;
            p->u[n].src = 0;
            p->u[n].src_off = (int)(32 * C + 16 * pi) + p->word * w;
            n++;
        }
    }
    size_t image_end = (size_t)p->entry_st_off + 8 * (size_t)p->entry_stack_n +
                       8 * (size_t)p->copy_words + 32 * C;
    bool has_image = false;
    int j = 0;
    for (size_t ui = 0; ui < U; ui++) {
        const ZeroCCType *t = &nf->param_types[C + ui];
        int memory_words = zc_tramp_memory_words(c, nf, t, ext80);
        int slots = memory_words ? memory_words : tramp_asm_slots(c, t);
        bool isfp = !memory_words && zc_tramp_param_is_fp(c, nf, t);
        if (ue_cnt[ui]) {
            ZcSysvSlot s[ZERO_CC_TRAMP_MAX_UNITS];
            int cnt = ue_cnt[ui];
            int fcnt = zc_sysv_place_value(c, nf->is_ms_abi, t, &gpr_run, &fp_run, &decl_stack_run,
                                          s, ZERO_CC_TRAMP_MAX_UNITS - n);
            if (fcnt < 0) return false;
            for (int w = 0; w < fcnt; w++, n++) {
                int e = j + (w < cnt ? w : cnt - 1);
                p->u[n].is_fp = s[w].fp;
                p->u[n].fin_slot = s[w].reg;
                p->u[n].fin_stack = s[w].stk;
                if (ue_reg[e] < 0) {
                    p->u[n].src = 3;
                    p->u[n].src_off = -(p->entry_st_off + 8 * ue_stk[e]);
                } else if (ue_isfp[e]) {
                    p->u[n].src = 2;
                    p->u[n].src_off = -(p->entry_fp_off + p->fp_stride * ue_reg[e]) +
                                      8 * (w - (e - j));
                } else {
                    p->u[n].src = 1;
                    p->u[n].src_off = -8 * (ue_reg[e] + 1);
                }
            }
            j += cnt;
            continue;
        }
        if (zc_x87_tramp_stack_words(t, ext80)) decl_stack_run = (decl_stack_run + 1) & ~1;
        ZcA64TrampHfa *h = &p->hfa[ui];
        if (h->lanes) {
            zc_a64_tramp_hfa_reserve(h, &image_end);
            has_image = true;
        }
        /* A rebuilt object of at most 16 bytes still travels in a GP pair. */
        if (c->tgt.isa == ISA_AARCH64 && (!h->lanes || t->size <= 16)) {
            a64_tramp_even(p->u, &n, &gpr_run, &decl_stack_run, t);
            if (gpr_run == 7 && a64_tramp_pair(t)) gpr_run = 8;
        }
        if (c->tgt.isa == ISA_RISCV64 && !isfp && t->size == 16 && t->align == 16 &&
            gpr_run >= p->gpr_cap && (decl_stack_run & 1) && n < ZERO_CC_TRAMP_MAX_UNITS)
            p->u[n++] = (ZeroCCTrampUnit){.fin_slot = -1, .fin_stack = decl_stack_run++,
                                          .src = 3, .src_off = p->entry_st_off};
        bool final_mem = memory_words || zc_tramp_record_spills(c, nf, t, gpr_run, fp_run);
        if (final_mem && is_x86 && t->align > 8) decl_stack_run = (decl_stack_run + 1) & ~1;
        if (c->tgt.isa == ISA_AARCH64 && isfp && zc_tramp_is_quad_cx(t) && fp_run + 2 > 8) {
            fp_run = 8;
            if ((decl_stack_run & 1) && n < ZERO_CC_TRAMP_MAX_UNITS)
                p->u[n++] = (ZeroCCTrampUnit){.fin_slot = -1, .fin_stack = decl_stack_run++, .src = 6};
            if (ue_isfp[j]) {
                for (int h = 0; h < 2; h++, j++) {
                    int base = p->entry_fp_off + p->fp_stride * ue_reg[j];
                    for (int w = 0; w < 2; w++) {
                        if (n >= ZERO_CC_TRAMP_MAX_UNITS) return false;
                        p->u[n++] = (ZeroCCTrampUnit){.fin_slot = -1, .fin_stack = decl_stack_run++,
                                                      .src = 2, .src_off = base - 8 * w};
                    }
                }
            } else {
                for (int w = 0; w < 4; w++, j++) {
                    if (n >= ZERO_CC_TRAMP_MAX_UNITS) return false;
                    p->u[n++] = (ZeroCCTrampUnit){.fin_slot = -1, .fin_stack = decl_stack_run++,
                                                  .src = 3, .src_off = p->entry_st_off + p->word * ue_stk[j]};
                }
            }
            continue;
        }
        if (c->tgt.isa == ISA_AARCH64 && isfp && zc_tramp_is_quad_scalar(t) && fp_run >= 8) {
            if ((decl_stack_run & 1) && n < ZERO_CC_TRAMP_MAX_UNITS)
                p->u[n++] = (ZeroCCTrampUnit){.fin_slot = -1, .fin_stack = decl_stack_run++, .src = 6};
            if (ue_isfp[j]) {
                int base = p->entry_fp_off + p->fp_stride * ue_reg[j++];
                for (int w = 0; w < 2; w++) {
                    if (n >= ZERO_CC_TRAMP_MAX_UNITS) return false;
                    p->u[n++] = (ZeroCCTrampUnit){.fin_slot = -1, .fin_stack = decl_stack_run++,
                                                  .src = 2, .src_off = base - 8 * w};
                }
            } else {
                for (int w = 0; w < 2; w++, j++) {
                    if (n >= ZERO_CC_TRAMP_MAX_UNITS) return false;
                    p->u[n++] = (ZeroCCTrampUnit){.fin_slot = -1, .fin_stack = decl_stack_run++,
                                                  .src = 3, .src_off = p->entry_st_off + p->word * ue_stk[j]};
                }
            }
            fp_run++;
            continue;
        }
        if (c->tgt.isa == ISA_RISCV32 && isfp &&
            ((zc_tramp_is_f32_cx(t) && fp_run + 2 > 8) ||
             (t->is_complex && t->tag == TYPE_DOUBLE && !t->is_long_double &&
              fp_run + 2 > 8 && !ue_isfp[j]))) {
            int rv32_words = zc_tramp_is_f32_cx(t) ? 2 : 1;
            for (int w = 0; w < rv32_words; w++) {
                if (n >= ZERO_CC_TRAMP_MAX_UNITS) return false;
                p->u[n].is_fp = false;
                p->u[n].fin_slot = gpr_run < p->gpr_cap ? gpr_run++ : -1;
                p->u[n].fin_stack = p->u[n].fin_slot < 0 ? decl_stack_run++ : -1;
                if (ue_isfp[j]) {
                    p->u[n].src = 2;
                    p->u[n].src_off = p->entry_fp_off + p->fp_stride * ue_reg[j];
                } else if (ue_reg[j] >= 0) {
                    p->u[n].src = 1;
                    p->u[n].src_off = p->entry_gpr_off + p->word * ue_reg[j];
                } else {
                    p->u[n].src = 3;
                    p->u[n].src_off = p->entry_st_off + p->word * ue_stk[j];
                }
                n++;
                j++;
            }
            continue;
        }
        if (c->tgt.isa == ISA_RISCV32 && isfp &&
            ((zc_tramp_is_f32_cx(t) && fp_run + 2 > 8) ||
             (t->is_complex && t->tag == TYPE_DOUBLE && !t->is_long_double &&
              fp_run + 2 > 8 && !ue_isfp[j]))) {
            int rv32_words = zc_tramp_is_f32_cx(t) ? 2 : 1;
            for (int w = 0; w < rv32_words; w++) {
                if (n >= ZERO_CC_TRAMP_MAX_UNITS) return false;
                p->u[n].is_fp = false;
                p->u[n].fin_slot = gpr_run < p->gpr_cap ? gpr_run++ : -1;
                p->u[n].fin_stack = p->u[n].fin_slot < 0 ? decl_stack_run++ : -1;
                if (ue_isfp[j]) {
                    p->u[n].src = 2;
                    p->u[n].src_off = p->entry_fp_off + p->fp_stride * ue_reg[j];
                } else if (ue_reg[j] >= 0) {
                    p->u[n].src = 1;
                    p->u[n].src_off = p->entry_gpr_off + p->word * ue_reg[j];
                } else {
                    p->u[n].src = 3;
                    p->u[n].src_off = p->entry_st_off + p->word * ue_stk[j];
                }
                n++;
                j++;
            }
            continue;
        }
        /* Sprint 1493: a half past fa7 keeps the integer convention. */
        if ((c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) &&
            (t->is_half || t->is_bf16) && isfp && fp_run >= 8) isfp = false;
        for (int w = 0; w < slots; w++) {
            if (n >= ZERO_CC_TRAMP_MAX_UNITS || (!h->lanes && j >= ue_n)) return false;
            p->u[n].is_fp = isfp;
            p->u[n].f32 = ue_f32[j];
            p->u[n].fin_slot = final_mem ? -1 : isfp ? (fp_run < 8 ? fp_run++ : -1)
                                    : (gpr_run < p->gpr_cap ? gpr_run++ : -1);
            p->u[n].fin_stack = p->u[n].fin_slot < 0 ? decl_stack_run++ : -1;
            if (h->lanes) { /* rebuilt object: address or words */
                p->u[n].src = t->size > 16 ? 5 : 1;
                p->u[n].src_off = h->top - (t->size > 16 ? 0 : 8 * w);
                n++;
                continue;
            }
            if (ue_img[j]) {
                p->u[n].src = ZC_RV_TRAMP_IMAGE_SRC;
                p->u[n].src_off = ue_img[j];
            } else if (ue_isfp[j]) {
                if (ue_reg[j] >= 0) {
                    p->u[n].src = 2;
                    p->u[n].src_off = p->entry_fp_off + p->fp_stride * ue_reg[j];
                    if (is_x86) p->u[n].src_off = -p->u[n].src_off;
                } else {
                    p->u[n].src = 3;
                    p->u[n].src_off = p->entry_st_off + p->word * ue_stk[j];
                    if (is_x86) p->u[n].src_off = -p->u[n].src_off;
                }
            } else if (ue_reg[j] >= 0) {
                p->u[n].src = 1;
                p->u[n].src_off = is_x86 ? -8 * (ue_reg[j] + 1)
                                         : p->entry_gpr_off + p->word * ue_reg[j];
            } else {
                p->u[n].src = 3;
                p->u[n].src_off = p->entry_st_off + p->word * ue_stk[j];
                if (is_x86) p->u[n].src_off = -p->u[n].src_off;
            }
            if (ue_hi4[j]) p->u[n].src_off -= 4;
            n++;
            j++;
        }
    }
    p->n = n;
    p->fin_stack_n = decl_stack_run;

    size_t D;
    if (is_x86) {
        D = (192 + 8 * (size_t)p->entry_stack_n + 15) & ~(size_t)15;
        if (decl_stack_run & 1) D += 8;
    } else if (c->tgt.isa == ISA_AARCH64) {
        D = 208 + 8 * (size_t)p->entry_stack_n + 8 * (size_t)p->copy_words;
        if (has_image) D = image_end;
        if (decl_stack_run & 1) D += 8;
        D = (D + 15) & ~(size_t)15;
        if (D > 4095) return false; /* imm12 frame */
    } else {
        int stack_bytes = 0;
        for (int i = 0; i < n; i++)
            if (p->u[i].fin_stack >= 0)
                stack_bytes += p->u[i].word ? 4 : p->u[i].is_fp ? 8 : p->word;
        int align = c->tgt.isa == ISA_AARCH32 ? 8 : 16;
        D = (size_t)p->entry_st_off + (size_t)p->word * (size_t)p->entry_stack_n +
            (size_t)p->word * (size_t)p->copy_words;
        if (is_32) D = zc_tramp_pre_push_frame(D, stack_bytes, align);
        else {
            int pad = ((stack_bytes + align - 1) & ~(align - 1)) - stack_bytes;
            D = (D + (size_t)pad + (size_t)align - 1) & ~((size_t)align - 1);
        }
    }
    zc_rv_tramp_place_image(&p->rv_img, p->u, p->n, D);
    p->frame = D + (size_t)p->rv_img.bytes;
    return true;
}

static void tramp_asm_emit_x86(ZeroCCCompiler *c, const ZeroCCFunction *nf,
                               const ZeroCCTrampAsmPlan *p, FILE *out) {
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
                                   const ZeroCCTrampAsmPlan *p, FILE *out) {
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
                                 const ZeroCCTrampAsmPlan *p, FILE *out) {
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
                                   const ZeroCCTrampAsmPlan *p, FILE *out) {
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
    fprintf(out, "\tmovw\tlr, #:lower16:%s\n", nf->tramp_ctx_name);
    fprintf(out, "\tmovt\tlr, #:upper16:%s\n", nf->tramp_ctx_name);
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
    ZeroCCTrampAsmPlan p;
    if (!nf->has_variadic_chain && !tramp_asm_build(c, nf, &p)) return;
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
        if (c->tgt.isa == ISA_AARCH32)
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
