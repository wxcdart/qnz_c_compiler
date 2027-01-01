/* RISC-V 64-bit nested-function trampoline stub, split out of riscv64.c */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/tramp_stub.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/riscv/riscv_common.h"
#include "zero_cc/isa/riscv/rv64_tramp_record.h"

void riscv64_emit_mov_imm(ZeroCCCompiler *c, int dst_reg, int64_t imm);

/* =====================================================================
 * Phase 3b (cross-ISA): trampoline stub for a capturing nested function.
 *
 * Mirrors zero_cc_aarch64_emit_tramp_stub for the RISC-V 64-bit
 * calling convention: GPR units take a0..a7, FP units fa0..fa7 (complex
 * = 2), >16B struct/union = one GPR unit (zerocc's hidden-pointer
 * convention - the >16B by-value struct capture is copied from ctx into
 * the stub frame and its address is passed). A >16B struct RETURN needs
 * nothing: the sret pointer takes the FIRST integer slot (a0) at the
 * USER call, and the stub's stream starts at a0 as well, so it passes
 * straight through untouched.
 *
 * Frame layout (s0 = entry_sp - 16, after `addi sp,-16; sd ra,8(sp);
 * sd s0,0(sp); mv s0,sp`):
 *   [s0+8]              stub's own ra (the caller's jal linked into RA,
 *                        the stack was untouched - like x30 on AArch64)
 *   [s0+16+8m]          entry stack unit m (stack arg 0 sits at [entry_sp])
 *   [s0-8-8g]           entry GPR arg saves (a0..a7)
 *   [s0-80-16f]         entry FP arg saves (fa0..fa7)
 *   [s0-208-8s]         entry stack unit saves
 *   [s0-208-8m-32ci-8w] >16B by-value capture copies
 * Scratch: t0 = ctx base, t1/t2 = GPR temps, ft8 = FP temp.
 * ===================================================================== */

void zero_cc_riscv_emit_tramp_stub(ZeroCCCompiler *c, const ZeroCCFunction *nf) {
    if (c->tgt.isa != ISA_RISCV64 && c->tgt.isa != ISA_RISCV32) return;
    if (nf->has_variadic_chain) {
        const int chain = 7; /* t2 */
        riscv_emit_u32(c, (uint32_t)(chain << 7) | 0x17u);
        riscv_emit_u32(c, rv64_I(chain, chain, 0, 0, 0x13));
        if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
            ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
            r->text_patch_offset = me_get_offset(c) - 4;
            snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", nf->tramp_ctx_name);
            r->is_call = false;
        } else zero_cc_reloc_overflow_note(c);
        /* The nested body can exceed JAL's reach. Use t1, leaving t2,
         * all public arguments and the caller's return address intact. */
        const int target = 6; /* t1 */
        int32_t disp = (int32_t)(nf->text_offset - me_get_offset(c));
        int32_t hi = (int32_t)(((int64_t)disp + 2048) >> 12);
        riscv_emit_u32(c, ((uint32_t)hi << 12) | (uint32_t)(target << 7) | 0x17u);
        riscv_emit_u32(c, rv64_I(0, target, 0, (int16_t)((int64_t)disp - (int64_t)hi * 4096), 0x67));
        return;
    }
    bool is_32 = (c->tgt.isa == ISA_RISCV32);
    int gpr_sz = is_32 ? 4 : 8;
    int f3_gpr = is_32 ? 2 : 3; /* funct3: 2 for lw/sw, 3 for ld/sd */
    size_t C = nf->nested_captured_count;
    size_t U = nf->param_count - C;

    int entry_gpr_off = gpr_sz;
    int entry_fp_off = zero_cc_riscv_tramp_fp_save_offset(gpr_sz);
    int entry_st_off = entry_fp_off + 8 * 16;
    bool has_sret = zc_tramp_ilp32_sret(c, nf);
    ZcRvTrampImage img = {0};
    ZeroCCTrampUnit u[ZERO_CC_TRAMP_MAX_UNITS];
    memset(u, 0, sizeof(u));
    int n = 0, entry_stack_n = 0, fin_stack_n = 0, copy_words = 0;
    if (is_32) {
        ZeroCCTrampPlan32 p;
        if (zc_tramp_rv32_build(nf, has_sret, entry_gpr_off, entry_fp_off,
                                entry_st_off, &p)) {
            memcpy(u, p.u, (size_t)p.n * sizeof(*u));
            n = p.n;
            entry_stack_n = p.entry_stack_n;
            fin_stack_n = p.fin_stack_n;
            goto tramp_frame;
        }
    }

    /* ---- pass 1: entry geometry of the USER call's units (same shared
     * stack-stream model as the AArch64 stub; register slot and shared
     * stack index are SEPARATE namespaces - see the AArch64 notes) ---- */
    bool ue_isfp[ZERO_CC_TRAMP_MAX_UNITS];
    int  ue_reg[ZERO_CC_TRAMP_MAX_UNITS];
    int  ue_stk[ZERO_CC_TRAMP_MAX_UNITS];
    bool ue_f32[ZERO_CC_TRAMP_MAX_UNITS] = {0};
    bool ue_hi4[ZERO_CC_TRAMP_MAX_UNITS] = {0};
    int ue_n = 0, e_gpr = has_sret, e_fp = 0, e_shared = 0;
    int ue_img[ZERO_CC_TRAMP_MAX_UNITS] = {0};
    for (size_t ui = 0; ui < U && ue_n < ZERO_CC_TRAMP_MAX_UNITS; ui++) {
        const ZeroCCType *t = &nf->param_types[C + ui];
        int slots = zero_cc_tramp_unit_slots_isa(t, c->tgt.isa);
        bool isfp = zero_cc_tramp_unit_is_fp_isa(t, c->tgt.isa);
        int top = zc_rv_tramp_record(c, t, entry_gpr_off, entry_fp_off, &e_gpr, &e_fp, &img);
        if (top) {
            for (int w = 0; w < slots && ue_n < ZERO_CC_TRAMP_MAX_UNITS; w++) {
                ue_isfp[ue_n] = false;
                ue_img[ue_n++] = top - 8 * w;
            }
            continue;
        }
        bool half = t->is_half || t->is_bf16;
        if ((!is_32 || half) && isfp && slots == 1 && e_fp >= 8 && e_gpr < 8 &&
            ue_n < ZERO_CC_TRAMP_MAX_UNITS) {
            /* LP64D: a named float past fa7 arrives in a GPR. */
            ue_isfp[ue_n] = false;
            ue_stk[ue_n] = -1;
            ue_reg[ue_n++] = e_gpr++;
            continue;
        }
        if (!is_32 && isfp && t->is_complex && t->tag == TYPE_DOUBLE && !t->is_long_double &&
            e_fp + 2 > 8 && ue_n + 2 <= ZERO_CC_TRAMP_MAX_UNITS) {
            /* LP64D: 2-double aggregate falls back to GPRs/stack without consuming fa7. */
            for (int w = 0; w < 2; w++) {
                ue_isfp[ue_n] = false;
                if (e_gpr < 8) { ue_reg[ue_n] = e_gpr++; ue_stk[ue_n] = -1; }
                else           { ue_reg[ue_n] = -1;      ue_stk[ue_n] = e_shared++; }
                ue_n++;
            }
            continue;
        }
        if (!is_32 && isfp && zc_tramp_is_f32_cx(t) && e_fp + 2 > 8 &&
            ue_n + 2 <= ZERO_CC_TRAMP_MAX_UNITS) {
            /* LP64D: packed 2-float aggregate falls back to 1 GPR/stack word without consuming fa7. */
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
        if (is_32 && isfp && zc_tramp_is_f32_cx(t) && e_fp + 2 > 8 &&
            ue_n + 2 <= ZERO_CC_TRAMP_MAX_UNITS) {
            for (int w = 0; w < 2; w++) {
                ue_isfp[ue_n] = false;
                if (e_gpr < 8) { ue_reg[ue_n] = e_gpr++; ue_stk[ue_n] = -1; }
                else           { ue_reg[ue_n] = -1;      ue_stk[ue_n] = e_shared++; }
                ue_n++;
            }
            continue;
        }
        if (is_32 && isfp && t->is_complex && t->tag == TYPE_DOUBLE && !t->is_long_double &&
            e_fp + 2 > 8 && ue_n < ZERO_CC_TRAMP_MAX_UNITS) {
            ue_isfp[ue_n] = false;
            if (e_gpr < 8) { ue_reg[ue_n] = e_gpr++; ue_stk[ue_n] = -1; }
            else           { ue_reg[ue_n] = -1;      ue_stk[ue_n] = e_shared++; }
            ue_n++;
            continue;
        }
        if (!is_32 && !isfp && t->size == 16 && t->align == 16 && e_gpr >= 8)
            e_shared += e_shared & 1; /* 16-byte stack slot */
        for (int w = 0; w < slots; w++) {
            /* Each word of a two-word value (record, or RV32 long long)
             * has its own entry register. */
            int sidx = (isfp ? e_fp : e_gpr) + w;
            ue_isfp[ue_n] = isfp;
            if (sidx < 8) { ue_reg[ue_n] = sidx; ue_stk[ue_n] = -1; }
            else          { ue_reg[ue_n] = -1;  ue_stk[ue_n] = e_shared++; }
            ue_n++;
        }
        if (isfp) e_fp += slots; else e_gpr += slots;
    }
    entry_stack_n = e_shared;

    /* ---- pass 2: final unit list (captures first, then user params) ---- */
    int gpr_run = has_sret, fp_run = 0, decl_stack_run = 0;
    if (has_sret)
        u[n++] = (ZeroCCTrampUnit){.fin_slot = 0, .fin_stack = -1,
                                 .src = 1, .src_off = entry_gpr_off};

    for (size_t ci = 0; ci < C; ci++) {
        if (nf->nested_capture_byref[ci]) {
            if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
            u[n].is_fp = false;
            u[n].fin_slot = gpr_run < 8 ? gpr_run++ : -1;
            u[n].fin_stack = u[n].fin_slot < 0 ? decl_stack_run++ : -1;
            u[n].src = 0;
            u[n].src_off = (int)(32 * ci);
            n++;
            continue;
        }
        const ZeroCCType *t = &nf->nested_capture_types[ci];
        int slots = zero_cc_tramp_unit_slots_isa(t, c->tgt.isa);
        bool isfp = zero_cc_tramp_unit_is_fp_isa(t, c->tgt.isa);
        bool big_struct = (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) &&
                          !zero_cc_type_is_vector(t) && t->size > (size_t)(is_32 ? 8 : 16);
        int words = (int)((t->size + (size_t)(gpr_sz - 1)) / (size_t)gpr_sz);
        for (int w = 0; w < slots; w++) {
            if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
            u[n].is_fp = isfp;
            u[n].fin_slot = isfp ? (fp_run < 8 ? fp_run++ : -1)
                                 : (gpr_run < 8 ? gpr_run++ : -1);
            u[n].fin_stack = u[n].fin_slot < 0 ? decl_stack_run++ : -1;
            if (big_struct) {
                if (w == 0) {
                    u[n].src = 5;
                    u[n].src_off = 208 + gpr_sz * entry_stack_n + 32 * (int)ci;
                    copy_words += words;
                }
            } else {
                u[n].src = 0;
                u[n].src_off = (int)(32 * ci) + gpr_sz * w;
            }
            n++;
        }
    }
    /* Sprint 99: nonlocal goto pairs, between captures and user params
     * (ctx words at 32*C + 16*i (rbp) and +8 (rsp)). */
    for (int pi = 0; pi < nf->goto_pair_count; pi++) {
        for (int w = 0; w < 2; w++) {
            if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
            u[n].is_fp = false;
            u[n].fin_slot = gpr_run < 8 ? gpr_run++ : -1;
            u[n].fin_stack = u[n].fin_slot < 0 ? decl_stack_run++ : -1;
            u[n].src = 0;
            u[n].src_off = (int)(32 * C + 16 * pi) + gpr_sz * w;
            n++;
        }
    }
    int j = 0;
    for (size_t ui = 0; ui < U; ui++) {
        const ZeroCCType *t = &nf->param_types[C + ui];
        int slots = zero_cc_tramp_unit_slots_isa(t, c->tgt.isa);
        bool isfp = zero_cc_tramp_unit_is_fp_isa(t, c->tgt.isa);
        if (!is_32 && !isfp && t->size == 16 && t->align == 16 && gpr_run >= 8 &&
            (decl_stack_run & 1) && n < ZERO_CC_TRAMP_MAX_UNITS) /* unused pad word */
            u[n++] = (ZeroCCTrampUnit){.fin_slot = -1, .fin_stack = decl_stack_run++,
                                       .src = 3, .src_off = entry_st_off};
        if (is_32 && isfp &&
            ((zc_tramp_is_f32_cx(t) && fp_run + 2 > 8) ||
             (t->is_complex && t->tag == TYPE_DOUBLE && !t->is_long_double &&
              fp_run + 2 > 8 && !ue_isfp[j]))) {
            int rv32_words = zc_tramp_is_f32_cx(t) ? 2 : 1;
            for (int w = 0; w < rv32_words; w++) {
                if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
                u[n].is_fp = false;
                u[n].fin_slot = gpr_run < 8 ? gpr_run++ : -1;
                u[n].fin_stack = u[n].fin_slot < 0 ? decl_stack_run++ : -1;
                if (ue_isfp[j]) {
                    u[n].src = 2;
                    u[n].src_off = entry_fp_off + 16 * ue_reg[j];
                } else if (ue_reg[j] >= 0) {
                    u[n].src = 1;
                    u[n].src_off = entry_gpr_off + gpr_sz * ue_reg[j];
                } else {
                    u[n].src = 3;
                    u[n].src_off = entry_st_off + gpr_sz * ue_stk[j];
                }
                n++;
                j++;
            }
            continue;
        }
        /* Sprint 1493: a half past fa7 keeps the integer convention, which
         * the nested callee reads; wider FP values go to its stack stream. */
        if ((t->is_half || t->is_bf16) && isfp && fp_run >= 8) isfp = false;
        for (int w = 0; w < slots; w++) {
            if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
            u[n].is_fp = isfp;
            u[n].f32 = ue_f32[j];
            u[n].fin_slot = isfp ? (fp_run < 8 ? fp_run++ : -1)
                                 : (gpr_run < 8 ? gpr_run++ : -1);
            u[n].fin_stack = u[n].fin_slot < 0 ? decl_stack_run++ : -1;
            if (ue_img[j]) {
                u[n].src = ZC_RV_TRAMP_IMAGE_SRC;
                u[n].src_off = ue_img[j];
            } else if (ue_isfp[j]) {
                if (ue_reg[j] >= 0) {
                    u[n].src = 2;
                    u[n].src_off = entry_fp_off + 16 * ue_reg[j];
                } else {
                    u[n].src = 3;
                    u[n].src_off = entry_st_off + gpr_sz * ue_stk[j];
                }
            } else if (ue_reg[j] >= 0) {
                u[n].src = 1;
                u[n].src_off = entry_gpr_off + gpr_sz * ue_reg[j];
            } else {
                u[n].src = 3;
                u[n].src_off = entry_st_off + gpr_sz * ue_stk[j];
            }
            if (ue_hi4[j]) u[n].src_off -= 4;
            n++;
            j++;
        }
    }
    fin_stack_n = decl_stack_run;

tramp_frame:;
    size_t D = (size_t)entry_st_off + (size_t)gpr_sz * (size_t)entry_stack_n + (size_t)gpr_sz * (size_t)copy_words;
    zc_rv_tramp_place_image(&img, u, n, D);
    D += (size_t)img.bytes;
    int stack_bytes = 0;
    for (int i = 0; i < n; i++) {
        if (u[i].fin_stack >= 0)
            stack_bytes += u[i].is_fp ? 8 : gpr_sz;
    }
    if (is_32) D = zc_tramp_pre_push_frame(D, stack_bytes, 16);
    else {
        int pad = ((stack_bytes + 15) & ~15) - stack_bytes;
        D = (D + (size_t)pad + 15) & ~(size_t)15;
    }

    /* a0..a7 = 10..17, fa0..fa7 = 10..17 (FP-numbering) */
    /* ---- prologue ---- */
    riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, -16, 0x13));    /* addi sp, sp, -16 */
    riscv_emit_u32(c, rv64_S(RV64_SP, RV64_RA, f3_gpr, 8, 0x23)); /* sw/sd ra, 8(sp) */
    riscv_emit_u32(c, rv64_S(RV64_SP, RV64_S0, f3_gpr, 0, 0x23)); /* sw/sd s0, 0(sp) */
    riscv_emit_u32(c, rv64_I(RV64_S0, RV64_SP, 0, 0, 0x13));      /* mv s0, sp */
    /* allocate the stub frame - WITHOUT this the entry saves below
     * write into the CALLER's live stack. D <= 2047 in practice; use
     * t0 for the (theoretical) large case. */
    if (D <= 2047) {
        riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, -(int32_t)D, 0x13));  /* addi sp, sp, -D */
    } else {
        riscv64_emit_mov_imm(c, RV64_T0, (int64_t)D); /* li t0, D (t0 free at entry) */
        riscv_emit_u32(c, rv64_R(RV64_SP, RV64_SP, RV64_T0, 0, 0x20));  /* sub sp, sp, t0 (f7=0x20) */
    }

    /* save entry GPR arg regs a0..a7 */
    for (int g = 0; g < 8; g++)
        riscv_emit_u32(c, rv64_S(RV64_S0, 10 + g, f3_gpr, -(int32_t)(entry_gpr_off + gpr_sz * g), 0x23));
    /* save entry FP arg regs fa0..fa7 */
    for (int f = 0; f < 8 && zc_hard_float(c); f++)
        riscv_emit_u32(c, rv64_S(RV64_S0, 10 + f, 3, -(int32_t)(entry_fp_off + 16 * f), 0x27));
    /* save entry stack units: [s0+16+gpr_sz*m] -> [s0-entry_st_off-gpr_sz*m] (via t1) */
    for (int s = 0; s < entry_stack_n; s++) {
        riscv_emit_u32(c, rv64_I(RV64_T1, RV64_S0, f3_gpr, 16 + gpr_sz * s, 0x03)); /* lw/ld t1, ... */
        riscv_emit_u32(c, rv64_S(RV64_S0, RV64_T1, f3_gpr, -(int32_t)(entry_st_off + gpr_sz * s), 0x23));
    }

    for (int i = 0; i < img.n; i++) { /* rebuild FP-register records */
        int width = img.copy[i].size == 8 ? 3 : img.copy[i].size == 4 ? 2 : img.copy[i].size == 2;
        riscv_emit_u32(c, rv64_I(RV64_T1, RV64_S0, 3, -img.copy[i].src, 0x03));
        riscv_emit_u32(c, rv64_S(RV64_S0, RV64_T1, width, -img.copy[i].dst, 0x23));
    }

    /* ctx base in t0: auipc+addi pair with the data reloc (same shape
     * as OP_MOV_GLOBAL - the ELF writer patches the addi's imm). */
    riscv_emit_u32(c, (uint32_t)(RV64_T0 << 7) | 0x17u);          /* auipc t0, 0 */
    riscv_emit_u32(c, (uint32_t)(RV64_T0 << 15) | (uint32_t)(RV64_T0 << 7) | 0x13u); /* addi t0, t0, 0 */
    if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
        ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
        r->text_patch_offset = me_get_offset(c) - 4;
        snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", nf->tramp_ctx_name);
        r->is_call = false;
    } else {
        zero_cc_reloc_overflow_note(c);
    }

    /* copy >16B (or >8B on RV32) by-value struct captures from ctx into the frame */
    for (size_t ci = 0; ci < C; ci++) {
        if (nf->nested_capture_byref[ci]) continue;
        const ZeroCCType *t = &nf->nested_capture_types[ci];
        bool big_struct = (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) &&
                          !zero_cc_type_is_vector(t) && t->size > (size_t)(is_32 ? 8 : 16);
        if (!big_struct) continue;
        int words = (int)((t->size + (size_t)(gpr_sz - 1)) / (size_t)gpr_sz);
        for (int w = 0; w < words; w++) {
            riscv_emit_u32(c, rv64_I(RV64_T1, RV64_T0, f3_gpr, 32 * (int)ci + gpr_sz * w, 0x03));
            riscv_emit_u32(c, rv64_S(RV64_S0, RV64_T1, f3_gpr,
                                     -(int32_t)(entry_st_off + gpr_sz * entry_stack_n + 32 * (int)ci + gpr_sz * w), 0x23));
        }
    }

    /* ---- place final REGISTER units ---- */
    for (int i = 0; i < n; i++) {
        ZeroCCTrampUnit *a = &u[i];
        if (a->fin_slot < 0) continue;
        int dst = 10 + a->fin_slot;   /* a0..a7 / fa0..fa7 */
        if (a->is_fp) {
            switch (a->src) {
            case 0:  /* ctx: fld dst, off(t0) */
                riscv_emit_u32(c, rv64_I(dst, RV64_T0, 3, a->src_off, 0x07));
                break;
            case 1:  /* entry GPR save */
            case 2:  /* entry FP save */
            case 3:  /* entry stack save */
                riscv_emit_u32(c, rv64_I(dst, RV64_S0, a->f32 ? 2 : 3, -a->src_off, 0x07));
                break;
            default: break;
            }
        } else {
            switch (a->src) {
            case 0:  /* ctx: lw/ld dst, off(t0) */
                riscv_emit_u32(c, rv64_I(dst, RV64_T0, f3_gpr, a->src_off, 0x03));
                break;
            case 1:  /* entry GPR save */
            case 2:  /* entry FP save */
            case 3:  /* entry stack save */
                riscv_emit_u32(c, rv64_I(dst, RV64_S0, f3_gpr, -a->src_off, 0x03));
                break;
            case 5:  /* address of the big-capture frame storage */
                riscv64_emit_mov_imm(c, RV64_T5, -(int64_t)a->src_off);
                riscv_emit_u32(c, rv64_R(dst, RV64_S0, RV64_T5, 0, 0)); /* add dst, s0, t5 */
                break;
            default: break;
            }
        }
    }

    /* ---- final STACK units: push in DESCENDING index order so unit 0
     * ends up at the lowest address = [sp] just before the jal = the
     * real fn's stack arg 0 (jal leaves SP untouched) ---- */
    for (int idx = fin_stack_n - 1; idx >= 0; idx--) {
        for (int i = 0; i < n; i++) {
            ZeroCCTrampUnit *a = &u[i];
            if (a->fin_stack != idx) continue;
            if (a->is_fp) {
                switch (a->src) {
                case 0:
                    riscv_emit_u32(c, rv64_I(28 /* ft8 */, RV64_T0, 3, a->src_off, 0x07));
                    break;
                case 1:
                case 2:
                case 3:
                    riscv_emit_u32(c, rv64_I(28, RV64_S0, a->f32 ? 2 : 3, -a->src_off, 0x07));
                    break;
                default: break;
                }
                riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, -8, 0x13)); /* addi sp, sp, -8 */
                riscv_emit_u32(c, rv64_S(RV64_SP, 28, 3, 0, 0x27));       /* fsd ft8, 0(sp) */
            } else {
                switch (a->src) {
                case 6:
                    riscv_emit_u32(c, rv64_I(RV64_T1, 0, 0, 0, 0x13));
                    break;
                case 0:
                    riscv_emit_u32(c, rv64_I(RV64_T1, RV64_T0, f3_gpr, a->src_off, 0x03));
                    break;
                case 1:
                case 3:
                    riscv_emit_u32(c, rv64_I(RV64_T1, RV64_S0, f3_gpr, -a->src_off, 0x03));
                    break;
                case 5:
                    riscv64_emit_mov_imm(c, RV64_T1, -(int64_t)a->src_off);
                    riscv_emit_u32(c, rv64_R(RV64_T1, RV64_S0, RV64_T1, 0, 0)); /* t1 = s0 - off */
                    break;
                default: break;
                }
                riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, -(int32_t)gpr_sz, 0x13)); /* addi sp, sp, -gpr_sz */
                riscv_emit_u32(c, rv64_S(RV64_SP, RV64_T1, f3_gpr, 0, 0x23));           /* sw/sd t1, 0(sp) */
            }
        }
    }

    /* 16-byte stack alignment at the jal: handled by the pre-push pad
     * in the prologue frame. jal leaves SP untouched (return address goes in ra). */
    size_t call_pos = me_get_offset(c);
    riscv_emit_u32(c, rv64_J(1 /* ra */, (int32_t)(nf->text_offset - call_pos)));

    /* the target's `ret` lands here: return to the original caller */
    riscv_emit_u32(c, rv64_I(RV64_SP, RV64_S0, 0, 0, 0x13));  /* addi sp, s0, 0 */
    riscv_emit_u32(c, rv64_I(RV64_RA, RV64_SP, f3_gpr, 8, 0x03));  /* lw/ld ra, 8(sp) */
    riscv_emit_u32(c, rv64_I(RV64_S0, RV64_SP, f3_gpr, 0, 0x03));  /* lw/ld s0, 0(sp) */
    riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, 16, 0x13)); /* addi sp, sp, 16 */
    riscv_emit_u32(c, 0x00008067u);                           /* ret (jalr zero, 0(ra)) */
}
