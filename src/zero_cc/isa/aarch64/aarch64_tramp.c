/* AArch64 raw emitter: nested-function trampoline stub, split out of aarch64.c */
#include <stdint.h>
#include <stdlib.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/tramp_stub.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/isa/aarch64/aarch64_internal.h"
#include "zero_cc/isa/aarch64/a64_tramp_hfa.h"

/* ldr dst, [x29, #-off] - 8B or FP (wide = d register), off <= 2048.
 * LDUR/STUR: base | imm9[20:12] | Rn[9:5] | Rt - covers -256..255
 * directly; deeper offsets go through a `sub x10` base. (The bases
 * 0xF84/0xF80/0xFC4/0xFC0 are the LDUR/STUR family - NOT the LDR/STR
 * unsigned-offset 0xF94/0xF90/0xFD4/0xFC0...0xF8C family, which is
 * 12-bit 8x-scaled.) */
void tramp64_ldr_neg(ZeroCCCompiler *c, int dst, uint32_t off, bool fp) {
    if (off <= 256) {
        arm64_emit_u32(c, (fp ? 0xFC400000u : 0xF8400000u) |
                          (((0x200u - off) & 0x1FFu) << 12) | (29u << 5) | (uint32_t)(dst & 0x1F));
    } else {
        arm64_emit_u32(c, 0xD1000000u | ((off & 0xFFFu) << 10) | (29u << 5) | 11u); /* sub x11, x29, #off */
        arm64_emit_u32(c, (fp ? 0xFD400000u : 0xF9400000u) | (11u << 5) | (uint32_t)(dst & 0x1F));
    }
}

static void tramp64_ldr_s_neg(ZeroCCCompiler *c, int dst, uint32_t off) {
    if (off <= 256) {
        arm64_emit_u32(c, 0xBC400000u | (((0x200u - off) & 0x1FFu) << 12) |
                          (29u << 5) | (uint32_t)(dst & 0x1F));
    } else {
        arm64_emit_u32(c, 0xD1000000u | ((off & 0xFFFu) << 10) | (29u << 5) | 11u);
        arm64_emit_u32(c, 0xBD400000u | (11u << 5) | (uint32_t)(dst & 0x1F));
    }
}

/* str src, [x29, #-off] - 8B or FP (wide = d register), off <= 2048 */
void tramp64_str_neg(ZeroCCCompiler *c, int src, uint32_t off, bool fp) {
    if (off <= 256) {
        arm64_emit_u32(c, (fp ? 0xFC000000u : 0xF8000000u) |
                          (((0x200u - off) & 0x1FFu) << 12) | (29u << 5) | (uint32_t)(src & 0x1F));
    } else {
        arm64_emit_u32(c, 0xD1000000u | ((off & 0xFFFu) << 10) | (29u << 5) | 11u); /* sub x11, x29, #off */
        arm64_emit_u32(c, (fp ? 0xFD000000u : 0xF9000000u) | (11u << 5) | (uint32_t)(src & 0x1F));  /* str src, [x11] */
    }
}

/* ldur/stur q, [x29, #-off]: an FP argument register is saved and restored
 * whole, so a binary128 long double survives the stub (Sprint 1283). The
 * entry FP saves sit within 256 bytes of x29. */
static void tramp64_q_neg(ZeroCCCompiler *c, int reg, uint32_t off, bool load) {
    arm64_emit_u32(c, (load ? 0x3CC00000u : 0x3C800000u) |
                      (((0x200u - off) & 0x1FFu) << 12) | (29u << 5) | (uint32_t)(reg & 0x1F));
}

void zero_cc_aarch64_emit_tramp_stub(ZeroCCCompiler *c, const ZeroCCFunction *nf) {
    size_t C = nf->nested_captured_count;
    size_t U = nf->param_count - C;

    /* ---- build the final unit list: captures + user params ---- */
    ZeroCCTrampUnit u[ZERO_CC_TRAMP_MAX_UNITS];
    memset(u, 0, sizeof(u));

    /* ---- pass 1: entry geometry of the USER call's units ----
     * The user call marshals the user params exactly like zerocc's own
     * CALL lowering: GPR/FP streams in declaration order up to the 8-
     * register cap, overflow units into ONE shared stack stream in
     * declaration order (the real fn's prologue reads them at
     * [frame + 16 + 8*stack_idx]). The stub sees the user args at
     * entry: regs x0..x7 / d0..d7, stack unit k at [x29+16+8k] (bl
     * links into x30 and leaves SP untouched, so stack arg 0 = [sp]).
     * NOTE: register slot and shared-stack index are SEPARATE namespaces
     * - a single table cannot encode both (an overflow unit's shared idx
     * 0..7 would collide with entry register slots 0..7). */
    bool ue_isfp[ZERO_CC_TRAMP_MAX_UNITS];
    int  ue_reg[ZERO_CC_TRAMP_MAX_UNITS];   /* reg slot 0..7, or -1 */
    int  ue_stk[ZERO_CC_TRAMP_MAX_UNITS];   /* shared stack idx, or -1 */
    bool ue_f32[ZERO_CC_TRAMP_MAX_UNITS] = {0};
    bool ue_hi4[ZERO_CC_TRAMP_MAX_UNITS] = {0};
    int ue_n = 0, e_gpr = 0, e_fp = 0, e_shared = 0;
    ZcA64TrampHfa hfa[ZERO_CC_TRAMP_MAX_UNITS];
    if (U > ZERO_CC_TRAMP_MAX_UNITS) return;
    for (size_t ui = 0; ui < U && ue_n < ZERO_CC_TRAMP_MAX_UNITS; ui++) {
        const ZeroCCType *t = &nf->param_types[C + ui];
        if (zc_a64_tramp_hfa_entry(c, nf, t, &e_fp, &e_shared, &hfa[ui])) continue;
        int slots = zero_cc_tramp_unit_slots(t);
        bool isfp = zero_cc_tramp_unit_is_fp(t);
        /* AAPCS64: a two-word record never splits between x7 and the stack. */
        a64_tramp_entry_pair(&e_gpr, &e_shared, t);
        if (isfp && t->is_complex && t->tag == TYPE_DOUBLE && !t->is_long_double && e_fp == 7)
            e_fp = 8; /* AAPCS64 C.2/C.3: 2-lane HFA never splits across d7 and stack. */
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
        for (int w = 0; w < slots; w++) {
            int sidx = (isfp ? e_fp : e_gpr) + w;
            ue_isfp[ue_n] = isfp;
            if (sidx < 8) { ue_reg[ue_n] = sidx; ue_stk[ue_n] = -1; }
            else          { ue_reg[ue_n] = -1;  ue_stk[ue_n] = e_shared++; }
            ue_n++;
        }
        if (isfp) e_fp += slots; else e_gpr += slots;
    }
    int entry_stack_n = e_shared;

    /* ---- pass 2: build the final unit list (captures + user params)
     * into the real nested fn's argument slots. Captures come FIRST
     * (they are the mangled fn's first params), then the user params. */
    int n = 0, gpr_run = 0, fp_run = 0, decl_stack_run = 0;
    int copy_words = 0;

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
        int slots = zero_cc_tramp_unit_slots(t);
        bool isfp = zero_cc_tramp_unit_is_fp(t);
        bool big_struct = (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) &&
                          !zero_cc_type_is_vector(t) && t->size > 16;
        int words = (int)((t->size + 7) / 8);
        a64_tramp_even(u, &n, &gpr_run, &decl_stack_run, t);
        if (gpr_run == 7 && a64_tramp_pair(t)) gpr_run = 8;
        for (int w = 0; w < slots; w++) {
            if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
            u[n].is_fp = isfp;
            u[n].fin_slot = isfp ? (fp_run < 8 ? fp_run++ : -1)
                                 : (gpr_run < 8 ? gpr_run++ : -1);
            u[n].fin_stack = u[n].fin_slot < 0 ? decl_stack_run++ : -1;
            if (big_struct) {
                /* one unit total: the ADDRESS of the ctx value copied
                 * into the stub frame (see the prologue copies). */
                if (w == 0) {
                    u[n].src = 5;
                    u[n].src_off = 208 + 8 * entry_stack_n + 32 * (int)ci;
                    copy_words += words;
                }
                /* slots for a big struct is always 1, so w>0 is dead */
            } else {
                u[n].src = 0;
                u[n].src_off = (int)(32 * ci) + 8 * w;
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
            u[n].src_off = (int)(32 * C + 16 * pi) + 8 * w;
            n++;
        }
    }
    int entry_gpr_off = 8;    /* first entry GPR save: [x29-8] */
    int entry_fp_off = 80;    /* first entry FP save: [x29-80] */
    int entry_st_off = 208;   /* first entry stack save: [x29-208] */

    size_t image_end = 208 + 8 * (size_t)entry_stack_n +
                       8 * (size_t)copy_words + 32 * C;
    int j = 0;                /* index into the ue_* entry tables */
    for (size_t ui = 0; ui < U; ui++) {
        const ZeroCCType *t = &nf->param_types[C + ui];
        int slots = zero_cc_tramp_unit_slots(t);
        bool isfp = zero_cc_tramp_unit_is_fp(t);
        if (hfa[ui].lanes) zc_a64_tramp_hfa_reserve(&hfa[ui], &image_end);
        /* A rebuilt object of at most 16 bytes still travels in a GP pair. */
        if (!hfa[ui].lanes || t->size <= 16) {
            a64_tramp_even(u, &n, &gpr_run, &decl_stack_run, t);
            if (gpr_run == 7 && a64_tramp_pair(t)) gpr_run = 8;
        }
        if (isfp && zc_tramp_is_quad_cx(t) && fp_run + 2 > 8) {
            fp_run = 8;
            if ((decl_stack_run & 1) && n < ZERO_CC_TRAMP_MAX_UNITS)
                u[n++] = (ZeroCCTrampUnit){.fin_slot = -1, .fin_stack = decl_stack_run++, .src = 6};
            if (ue_isfp[j]) {
                for (int h = 0; h < 2; h++, j++) {
                    int base = entry_fp_off + 16 * ue_reg[j];
                    for (int w = 0; w < 2; w++) {
                        if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
                        u[n++] = (ZeroCCTrampUnit){.fin_slot = -1, .fin_stack = decl_stack_run++,
                                                   .src = 2, .src_off = base - 8 * w};
                    }
                }
            } else {
                for (int w = 0; w < 4; w++, j++) {
                    if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
                    u[n++] = (ZeroCCTrampUnit){.fin_slot = -1, .fin_stack = decl_stack_run++,
                                               .src = 3, .src_off = entry_st_off + 8 * ue_stk[j]};
                }
            }
            continue;
        }
        if (isfp && zc_tramp_is_quad_scalar(t) && fp_run >= 8) {
            if ((decl_stack_run & 1) && n < ZERO_CC_TRAMP_MAX_UNITS)
                u[n++] = (ZeroCCTrampUnit){.fin_slot = -1, .fin_stack = decl_stack_run++, .src = 6};
            if (ue_isfp[j]) {
                int base = entry_fp_off + 16 * ue_reg[j++];
                for (int w = 0; w < 2; w++) {
                    if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
                    u[n++] = (ZeroCCTrampUnit){.fin_slot = -1, .fin_stack = decl_stack_run++,
                                               .src = 2, .src_off = base - 8 * w};
                }
            } else {
                for (int w = 0; w < 2; w++, j++) {
                    if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
                    u[n++] = (ZeroCCTrampUnit){.fin_slot = -1, .fin_stack = decl_stack_run++,
                                               .src = 3, .src_off = entry_st_off + 8 * ue_stk[j]};
                }
            }
            fp_run++;
            continue;
        }
        for (int w = 0; w < slots; w++) {
            if (n >= ZERO_CC_TRAMP_MAX_UNITS) return;
            u[n].is_fp = isfp;
            u[n].f32 = ue_f32[j];
            u[n].fin_slot = isfp ? (fp_run < 8 ? fp_run++ : -1)
                                 : (gpr_run < 8 ? gpr_run++ : -1);
            u[n].fin_stack = u[n].fin_slot < 0 ? decl_stack_run++ : -1;
            if (hfa[ui].lanes) { /* rebuilt object: address or words */
                u[n].src = t->size > 16 ? 5 : 1;
                u[n].src_off = hfa[ui].top - (t->size > 16 ? 0 : 8 * w);
                n++;
                continue;
            }
            if (ue_isfp[j]) {
                if (ue_reg[j] >= 0) {
                    u[n].src = 2;                       /* entry FP save */
                    u[n].src_off = entry_fp_off + 16 * ue_reg[j];
                } else {
                    u[n].src = 3;                       /* shared entry stack */
                    u[n].src_off = entry_st_off + 8 * ue_stk[j];
                }
            } else if (ue_reg[j] >= 0) {
                u[n].src = 1;                           /* entry GPR save */
                u[n].src_off = entry_gpr_off + 8 * ue_reg[j];
            } else {
                u[n].src = 3;                           /* shared entry stack */
                u[n].src_off = entry_st_off + 8 * ue_stk[j];
            }
            if (ue_hi4[j]) u[n].src_off -= 4;
            n++;
            j++;
        }
    }
    int fin_stack_n = decl_stack_run;

    size_t D = 208 + 8 * (size_t)entry_stack_n + 8 * (size_t)copy_words;
    for (size_t ui = 0; ui < U; ui++)
        if (hfa[ui].lanes) D = image_end;
    if (decl_stack_run & 1) D += 8; /* pre-push alignment pad (CALL model) */
    D = (D + 15) & ~(size_t)15;
    if (D > 4095) return; /* imm12 frame: leave the stub undefined */

    /* ---- prologue ---- */
    arm64_emit_u32(c, 0xA9BF7BFDu);  /* stp x29, x30, [sp, #-16]! */
    arm64_emit_u32(c, 0x910003FDu);  /* mov x29, sp */
    arm64_emit_u32(c, 0xD10003FFu | ((D & 0xFFFu) << 10));  /* sub sp, sp, #D */

    /* save entry GPR arg regs x0..x7 */
    for (int g = 0; g < 8; g++)
        tramp64_str_neg(c, g, entry_gpr_off + 8 * g, false);
    /* save entry FP arg regs q0..q7 */
    for (int f = 0; f < 8; f++)
        tramp64_q_neg(c, f, entry_fp_off + 16 * f, false);
    /* save entry stack units: [x29+16+8m] -> [x29-208-8m] (via x10) */
    for (int s = 0; s < entry_stack_n; s++) {
        arm64_emit_u32(c, 0xF9400000u | ((((16u + 8u * (uint32_t)s) / 8u) << 10) | (29u << 5)) | 10u); /* ldr x10, [x29, #16+8s] */
        tramp64_str_neg(c, 10, entry_st_off + 8 * s, false);
    }

    /* rebuild HFA arguments while v0..v7 still hold the entry values */
    for (size_t ui = 0; ui < U; ui++) {
        const ZcA64TrampHfa *h = &hfa[ui];
        if (!h->lanes) continue;
        arm64_emit_u32(c, 0xD1000000u | ((uint32_t)h->top << 10) | (29u << 5) | 11u); /* sub x11, x29, #top */
        if (h->reg >= 0) {
            uint32_t op = h->lane_bytes == 2 ? 0x7D000000u : h->lane_bytes == 4 ? 0xBD000000u
                        : h->lane_bytes == 8 ? 0xFD000000u : 0x3D800000u;
            for (unsigned l = 0; l < h->lanes; l++) /* str h/s/d/q, [x11, #l] */
                arm64_emit_u32(c, op | (l << 10) | (11u << 5) | (uint32_t)(h->reg + (int)l));
        } else {
            for (unsigned w = 0; w < h->words; w++) {
                arm64_emit_u32(c, 0xF9400000u | ((2u + (uint32_t)h->stk + w) << 10) | (29u << 5) | 10u); /* ldr x10, [x29, #16+8k] */
                arm64_emit_u32(c, 0xF9000000u | (w << 10) | (11u << 5) | 10u); /* str x10, [x11, #8w] */
            }
        }
    }

    /* ctx base in x9: adrp+add with the data reloc (same shape as
     * OP_MOV_GLOBAL - the ELF writer adds the companion hi21). */
    arm64_emit_u32(c, 0x90000000u | 9u);          /* adrp x9, 0 */
    arm64_emit_u32(c, 0x91000000u | (9u << 5) | 9u); /* add x9, x9, #0 */
    if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
        ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
        r->text_patch_offset = me_get_offset(c) - 4;
        snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", nf->tramp_ctx_name);
        r->is_call = false;
    } else {
        zero_cc_reloc_overflow_note(c);
    }

    /* copy >16B by-value struct captures from ctx into the frame
     * (storage for capture ci sits at [x29 - (208 + 8m + 32ci + 8w)] -
     * same expression the pointer unit's src_off uses). */
    for (size_t ci = 0; ci < C; ci++) {
        if (nf->nested_capture_byref[ci]) continue;
        const ZeroCCType *t = &nf->nested_capture_types[ci];
        bool big_struct = (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) &&
                          !zero_cc_type_is_vector(t) && t->size > 16;
        if (!big_struct) continue;
        int words = (int)((t->size + 7) / 8);
        for (int w = 0; w < words; w++) {
            arm64_emit_u32(c, 0xF9400000u | ((((32u * (uint32_t)ci) + 8u * (uint32_t)w) / 8u) << 10) | (9u << 5) | 10u); /* ldr x10, [x9, #32ci+8w] */
            tramp64_str_neg(c, 10, entry_st_off + 8 * entry_stack_n + 32 * (int)ci + 8 * w, false);
        }
    }

    /* ---- place final REGISTER units ---- */
    for (int i = 0; i < n; i++) {
        ZeroCCTrampUnit *a = &u[i];
        if (a->fin_slot < 0) continue;
        if (a->is_fp) {
            switch (a->src) {
            case 0:  /* ctx: ldr d_dst, [x9, #off] */
                arm64_emit_u32(c, 0xFD400000u | (((uint32_t)a->src_off / 8u) << 10) | (9u << 5) | (uint32_t)(a->fin_slot & 0x1F));
                break;
            case 2:  /* entry FP save */
                tramp64_q_neg(c, a->fin_slot, (uint32_t)a->src_off, true);
                break;
            case 3:  /* entry stack save (FP stack unit) */
                if (a->f32) tramp64_ldr_s_neg(c, a->fin_slot, (uint32_t)a->src_off);
                else tramp64_ldr_neg(c, a->fin_slot, (uint32_t)a->src_off, true);
                break;
            default: break;
            }
        } else {
            switch (a->src) {
            case 0:  /* ctx: ldr x_dst, [x9, #off] */
                arm64_emit_u32(c, 0xF9400000u | (((uint32_t)a->src_off / 8u) << 10) | (9u << 5) | (uint32_t)(a->fin_slot & 0x1F));
                break;
            case 1:  /* entry GPR save */
            case 3:  /* entry stack save */
                tramp64_ldr_neg(c, a->fin_slot, (uint32_t)a->src_off, false);
                break;
            case 5:  /* address of the big-capture frame storage */
                arm64_emit_u32(c, 0xD1000000u | (((uint32_t)a->src_off & 0xFFFu) << 10) | (29u << 5) | 10u); /* sub x10, x29, #off */
                arm64_emit_u32(c, 0xAA0003E0u | (10u << 16) | (uint32_t)(a->fin_slot & 0x1F));  /* mov x_dst, x10 */
                break;
            default: break;
            }
        }
    }

    /* ---- final STACK units: push in DESCENDING index order so unit 0
     * ends up at the lowest address (= [sp] just before the bl, which
     * is [sp+8] at the callee - the shared stream's slot 0) ---- */
    for (int idx = fin_stack_n - 1; idx >= 0; idx--) {
        for (int i = 0; i < n; i++) {
            ZeroCCTrampUnit *a = &u[i];
            if (a->fin_stack != idx) continue;
            if (a->is_fp) {
                switch (a->src) {
                case 0:
                    arm64_emit_u32(c, 0xFD400000u | (((uint32_t)a->src_off / 8u) << 10) | (9u << 5) | 9u); /* ldr d9, [x9, #off] */
                    break;
                case 2:
                case 3:
                    if (a->f32) tramp64_ldr_s_neg(c, 9, (uint32_t)a->src_off);
                    else tramp64_ldr_neg(c, 9, (uint32_t)a->src_off, true);
                    break;
                default: break;
                }
                arm64_emit_u32(c, 0xFC1F8FE0u | 9u); /* str d9, [sp, #-8]! */
            } else {
                switch (a->src) {
                case 0:
                    arm64_emit_u32(c, 0xF9400000u | (((uint32_t)a->src_off / 8u) << 10) | (9u << 5) | 10u); /* ldr x10, [x9, #off] */
                    break;
                case 1:
                case 2:
                case 3:
                    tramp64_ldr_neg(c, 10, (uint32_t)a->src_off, false);
                    break;
                case 5:
                    arm64_emit_u32(c, 0xD1000000u | (((uint32_t)a->src_off & 0xFFFu) << 10) | (29u << 5) | 10u); /* sub x10, x29, #off */
                    break;
                default: break;
                }
                arm64_emit_u32(c, 0xF81F8FE0u | 10u); /* str x10, [sp, #-8]! */
            }
        }
    }

    /* 16-byte stack alignment at the bl: handled by the pre-push pad in
     * the prologue (same model as zerocc's OP_CALL lowering: pad 8 when
     * fin_stack_n is ODD, BEFORE the pushes - a post-push pad would shift
     * the stack units away from [entry_sp], where the real fn's prologue
     * reads the shared stream). bl leaves SP untouched. */

    /* bl the real nested function - same text image, exact imm26
     * (AArch64 bl is PC-relative with PC = the bl's own address). */
    size_t call_pos = me_get_offset(c);
    arm64_emit_u32(c, 0x94000000u | (uint32_t)(((int64_t)(nf->text_offset - call_pos) >> 2) & 0x3FFFFFFu));

    /* the target's `ret` lands here: return to the original caller */
    arm64_emit_u32(c, 0x910003BFu);  /* mov sp, x29 */
    arm64_emit_u32(c, 0xA8C17BFDu);  /* ldp x29, x30, [sp], #16 */
    arm64_emit_u32(c, 0xD65F03C0u);  /* ret */
}
