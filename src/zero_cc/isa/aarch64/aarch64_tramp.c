/* AArch64 raw emitter: nested-function trampoline stub, split out of aarch64.c */
#include <stdint.h>
#include <stdlib.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/tramp_stub.h"
#include "zero_cc/isa/tramp_plan.h"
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
    ZeroCCTrampPlan p;
    if (!zc_tramp_build_plan(c, nf, &p)) return;
    const ZeroCCTrampUnit *u = p.u;
    int n = p.n, entry_stack_n = p.entry_stack_n, fin_stack_n = p.fin_stack_n;
    int entry_gpr_off = p.entry_gpr_off, entry_fp_off = p.entry_fp_off, entry_st_off = p.entry_st_off;
    const ZcA64TrampHfa *hfa = p.hfa;
    size_t D = p.frame;
    size_t C = nf->nested_captured_count, U = nf->param_count - C;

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
        const ZeroCCTrampUnit *a = &u[i];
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
            const ZeroCCTrampUnit *a = &u[i];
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
