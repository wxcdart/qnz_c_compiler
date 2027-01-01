/* PASS: extend_elide   FILE: src/zero_cc/opt/opt_extend.c
 * REQUIRES:   a buildable CFG; user temps and GPR VREG tokens only.
 * PRESERVES:  value semantics and flags (backend extends set no flags);
 *             DIV/MOD width marks (they also encode signedness) and
 *             OP_OVF_TRAP-adjacent marks are never cleared.
 * REFUSES:    setjmp/longjmp/nonlocal goto/computed goto/asm-goto
 *             functions (edges the CFG does not model), implausibly
 *             large temp/block spaces, and any producer it cannot
 *             classify (that temp's state becomes unknown).
 * STRATEGY:   forward dataflow over the CFG.  Per temp a guarantee mask
 *             records the widths (8/16/32) the value is known to be
 *             sign-extended from and/or zero-extended from, closed
 *             under the implications between widths.  Joins intersect
 *             predecessor guarantees, so a fact must hold on every
 *             path (Sprint 528/529 join-use lesson); loops iterate to
 *             a fixpoint before anything is rewritten.  Only then are
 *             redundant in-place SEXT/ZEXT ops become NOPs; x86-64
 *             O2/O3 redundant byte and unmarked user-temp halfword
 *             extends to a distinct result are replaced by copies, and
 *             proven width marks are cleared.
 * ASSUMES:    byte/halfword loads zero-extend on all five backends;
 *             OP_LOAD_32 zero-extends except on riscv64, where lw
 *             sign-extends (gated by the cross emitter diff since
 *             Sprint 562); a width mark
 *             canonicalizes its result at emission; user-temp values
 *             survive calls (register allocation spills them) while
 *             GPR VREG tokens do not.
 * GATES:      make test, test-opt, isa-qemu strict, cross emitter
 *             diff, type-tag/verify scan, runperf ceilings.
 */
#include "zero_cc/opt/opt_extend.h"
#include <stdlib.h>
#include <string.h>
#include "zero_cc/opt/cfg.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/types/symbols.h"

/* Guarantee bits: value is already extended from this width. */
enum {
    EXT_S8 = 1u << 0, EXT_S16 = 1u << 1, EXT_S32 = 1u << 2,
    EXT_Z8 = 1u << 3, EXT_Z16 = 1u << 4, EXT_Z32 = 1u << 5,
    EXT_ALL = EXT_S8 | EXT_S16 | EXT_S32 | EXT_Z8 | EXT_Z16 | EXT_Z32
};

/* Close a guarantee mask under width implications:
 * sign-extended from 8 => from 16 and 32; zero-extended from 8 =>
 * zero from 16/32 and sign from 16/32 (value < 256); zero from 16 =>
 * zero from 32 and sign from 32.  Zero from 32 implies nothing about
 * sign from 32. */
static uint8_t ext_close(unsigned m) {
    if (m & EXT_S8) m |= EXT_S16 | EXT_S32;
    if (m & EXT_S16) m |= EXT_S32;
    if (m & EXT_Z8) m |= EXT_Z16 | EXT_Z32 | EXT_S16 | EXT_S32;
    if (m & EXT_Z16) m |= EXT_Z32 | EXT_S32;
    return (uint8_t)(m & EXT_ALL);
}

/* Guarantee established by extending from `bytes` (1/2/4). */
static uint8_t ext_from(int bytes, int sign) {
    if (sign)
        return ext_close(bytes == 1 ? EXT_S8 : bytes == 2 ? EXT_S16 : EXT_S32);
    return ext_close(bytes == 1 ? EXT_Z8 : bytes == 2 ? EXT_Z16 : EXT_Z32);
}

/* Guarantee for a value known to fit a signed/unsigned `bits`-wide
 * field (bitfield width marks carry 3..7). */
static uint8_t ext_from_bits(int bits, int sign) {
    if (sign) {
        if (bits <= 8) return ext_close(EXT_S8);
        if (bits <= 16) return ext_close(EXT_S16);
        return ext_close(EXT_S32);
    }
    if (bits <= 8) return ext_close(EXT_Z8);
    if (bits <= 16) return ext_close(EXT_Z16);
    return ext_close(EXT_Z32);
}

static uint8_t ext_of_imm(int64_t v) {
    unsigned m = 0;
    if (v >= -128 && v <= 127) m |= EXT_S8;
    if (v >= -32768 && v <= 32767) m |= EXT_S16;
    if (v >= INT32_MIN && v <= INT32_MAX) m |= EXT_S32;
    if (v >= 0 && v <= 0xFF) m |= EXT_Z8;
    if (v >= 0 && v <= 0xFFFF) m |= EXT_Z16;
    if (v >= 0 && v <= 0xFFFFFFFFLL) m |= EXT_Z32;
    return ext_close(m);
}

/* Does guarantee `m` already prove extension from `bytes`/`sign`? */
static int ext_proves(uint8_t m, int bytes, int sign) {
    unsigned need = sign ? (bytes == 1 ? EXT_S8 : bytes == 2 ? EXT_S16 : EXT_S32)
                         : (bytes == 1 ? EXT_Z8 : bytes == 2 ? EXT_Z16 : EXT_Z32);
    return (m & need) != 0;
}

typedef struct {
    ZeroCCCompiler *c;
    const Instr *instrs;
    size_t count;
    size_t slots;      /* user temp ids [0, user_slots) + 16 GPR VREGs */
    size_t user_slots;
    int ptr_size;
    int load32_sign; /* riscv64 lw sign-extends; other LOAD_32 zero-extend */
} ExtCtx;

/* Slot index for a tracked temp, or -1. */
static long ext_slot(const ExtCtx *x, uint32_t temp) {
    if (zc_temp_is_user(temp))
        return temp < x->user_slots ? (long)temp : -1;
    if (zc_temp_is_gpr_vreg(temp))
        return (long)(x->user_slots + (size_t)zc_vreg_hw_num(temp));
    return -1;
}

static uint8_t ext_state_of(const ExtCtx *x, const uint8_t *state, uint32_t temp) {
    long s = ext_slot(x, temp);
    return s >= 0 ? state[s] : 0;
}

/* Ops whose temp_dest is packed metadata, not a definition. */
static int ext_packed_dest(uint16_t op) {
    switch (op) {
        case OP_CALL: case OP_CALL_INDIRECT: case OP_SYSCALL:
        case OP_CLONE: case OP_ASM:
            return 1;
        default:
            return 0;
    }
}

/* Result guarantee of one instruction, before any width mark.
 * `state` is the guarantee state on entry to the instruction. */
static uint8_t ext_result_state(const ExtCtx *x, const Instr *in,
                                const uint8_t *state) {
    uint8_t a = ext_state_of(x, state, in->temp_src1);
    uint8_t b = ext_state_of(x, state, in->temp_src2);
    switch (in->op) {
        case OP_MOV_IMM:
            return ext_of_imm(in->imm64);
        case OP_MOV_REG:
            return a;
        case OP_LOAD_BYTE:
            return ext_from(1, 0);
        case OP_LOAD_16:
            return ext_from(2, 0);
        case OP_LOAD_32:
            return ext_from(4, x->load32_sign);
        case OP_COND_SET: case OP_LNOT: case OP_ATOMIC_CMPXCHG_BOOL:
            return EXT_ALL; /* 0 or 1 */
        case OP_SEXT8: case OP_SEXT16: case OP_SEXT32: {
            int bytes = in->op == OP_SEXT8 ? 1 : in->op == OP_SEXT16 ? 2 : 4;
            unsigned m = ext_from(bytes, 1);
            /* A value already both sign- and zero-extended from the
             * same width is non-negative there, so the sign extension
             * also zero-extends. */
            if (ext_proves(a, bytes, 1) && ext_proves(a, bytes, 0))
                m |= ext_from(bytes, 0);
            return ext_close(m);
        }
        case OP_ZEXT8: case OP_ZEXT16: case OP_ZEXT32: {
            int bytes = in->op == OP_ZEXT8 ? 1 : in->op == OP_ZEXT16 ? 2 : 4;
            unsigned m = ext_from(bytes, 0);
            if (ext_proves(a, bytes, 1) && ext_proves(a, bytes, 0))
                m |= ext_from(bytes, 1);
            return ext_close(m);
        }
        case OP_AND:
            /* A zero-extended operand bounds the result; a guarantee
             * both operands share survives bitwise ops. */
            return ext_close((unsigned)(a & b) |
                             (a & (EXT_Z8 | EXT_Z16 | EXT_Z32)) |
                             (b & (EXT_Z8 | EXT_Z16 | EXT_Z32)));
        case OP_OR: case OP_XOR:
            return ext_close((unsigned)(a & b));
        case OP_NOT:
            /* ~x stays in a signed width x was sign-extended from. */
            return ext_close((unsigned)(a & (EXT_S8 | EXT_S16 | EXT_S32)));
        case OP_SAR:
            /* Arithmetic shift right preserves sign extension. */
            return ext_close((unsigned)(a & (EXT_S8 | EXT_S16 | EXT_S32)));
        case OP_SHR:
            /* Logical shift right preserves zero extension. */
            return ext_close((unsigned)(a & (EXT_Z8 | EXT_Z16 | EXT_Z32)));
        default:
            return 0;
    }
}

/* Guarantee after the instruction, width mark included: the emitter
 * canonicalizes a marked result, so the mark's extension holds
 * regardless of the producer. */
static uint8_t ext_after_state(const ExtCtx *x, const Instr *in,
                               const uint8_t *state) {
    int w = 0, sign = 0;
    if (zc_mark_extend(in, &w, &sign)) {
        if (w == 1 || w == 2 || w == 4) return ext_from(w, sign);
        if (w >= 3 && w <= 7) return ext_from_bits(w, sign);
        return 0; /* width-8 mark: no narrow guarantee */
    }
    return ext_result_state(x, in, state);
}

/* Apply one instruction's transfer to `state`.  When `rewrite` is set,
 * proven-redundant extends/marks are removed in the IR as well; the
 * state evolution is identical either way (a removed extend was a
 * no-op, a cleared mark's canonicalization was already proven). */
static void ext_transfer(ExtCtx *x, size_t idx, uint8_t *state, int rewrite) {
    Instr *in = rewrite ? ir_get(x->c, idx) : (Instr *)&x->instrs[idx];

    if (in->op == OP_NOP || in->op == OP_DEAD) return;

    /* Calls and asm clobber the GPR VREG tokens; user temps survive
     * (spilled by register allocation).  Asm output temps are defined
     * by the following OP_ASM_ARG payload. */
    if (in->op == OP_CALL || in->op == OP_CALL_INDIRECT ||
        in->op == OP_SYSCALL || in->op == OP_CLONE || in->op == OP_ASM) {
        for (int r = 0; r < 16; r++) state[x->user_slots + (size_t)r] = 0;
        return;
    }
    if (in->op == OP_ASM_ARG) {
        if (in->cond == ZC_ASM_OP_OUT_R || in->cond == ZC_ASM_OP_INOUT_R) {
            long s = ext_slot(x, in->temp_src1);
            if (s >= 0) state[s] = 0;
        }
        return;
    }
    if (ext_packed_dest(in->op)) return;
    if (in->temp_dest == TEMP_NONE) return;

    long slot = ext_slot(x, in->temp_dest);
    if (slot < 0) return;

    if (rewrite) {
        int bytes = 0, sign = 0;
        switch (in->op) {
            case OP_SEXT8: bytes = 1; sign = 1; break;
            case OP_SEXT16: bytes = 2; sign = 1; break;
            case OP_SEXT32: bytes = 4; sign = 1; break;
            case OP_ZEXT8: bytes = 1; sign = 0; break;
            case OP_ZEXT16: bytes = 2; sign = 0; break;
            case OP_ZEXT32: bytes = 4; sign = 0; break;
            default: break;
        }
        bool separate_halfword = bytes == 2 && in->width == 0 &&
                                 zc_temp_is_user(in->temp_src1) && zc_temp_is_user(in->temp_dest);
        if ((bytes == 1 || separate_halfword) && in->temp_src1 != in->temp_dest &&
            x->c->tgt.isa == ISA_X86_64 && x->c->opts.opt_level >= OPT_LEVEL_O2 &&
            ext_proves(ext_state_of(x, state, in->temp_src1), bytes, sign)) {
            /* Keep the separate destination definition, but reuse the
             * incoming value only when already canonical at this use. */
            in->op = OP_MOV_REG;
            in->width = 0;
            in->imm64 = 0;
        }
        if (bytes && in->temp_src1 == in->temp_dest) {
            /* On a 32-bit target a 32-bit in-place extend is the
             * identity on the whole register. */
            int proven = (bytes == 4 && x->ptr_size == 4) ||
                         ext_proves(state[slot], bytes, sign);
            if (proven) {
                in->op = OP_NOP;
                in->temp_dest = TEMP_NONE;
                in->temp_src1 = TEMP_NONE;
                in->temp_src2 = TEMP_NONE;
                in->width = 0;
                return; /* state unchanged: the extend was a no-op */
            }
        }
        /* Clear a width mark whose canonicalization the producer
         * already proves.  DIV/MOD marks also encode signedness;
         * a mark adjacent to OP_OVF_TRAP participates in the
         * clean-value deferral; both stay. */
        int w = 0, msign = 0;
        if (in->op != OP_DIV && in->op != OP_MOD &&
            zc_mark_extend(in, &w, &msign) && (w == 1 || w == 2 || w == 4) &&
            !(idx + 1 < x->count && x->instrs[idx + 1].op == OP_OVF_TRAP) &&
            ext_proves(ext_result_state(x, in, state), w, msign)) {
            in->width = 0;
        }
    }

    state[slot] = ext_after_state(x, in, state);
}

void opt_extend_elide(ZeroCCCompiler *c) {
    size_t count = ir_get_count(c);
    if (count == 0) return;
    const Instr *instrs = ir_get_buffer(c);

    /* Refuse shapes whose control flow the CFG does not model, and
     * size the temp space. */
    size_t user_slots = VREG_USER_START;
    for (size_t i = 0; i < count; i++) {
        const Instr *in = &instrs[i];
        switch (in->op) {
            case OP_SETJMP: case OP_LONGJMP: case OP_NONLOCAL_GOTO:
            case OP_JMP_INDIRECT: case OP_ASM_LABEL:
                return;
            case OP_ASM:
                if (in->cond & 2) return; /* asm goto */
                break;
            default:
                break;
        }
        uint32_t temps[3] = { in->temp_dest, in->temp_src1, in->temp_src2 };
        for (int k = 0; k < 3; k++) {
            if (zc_temp_is_user(temps[k]) && temps[k] + 1 > user_slots)
                user_slots = temps[k] + 1;
        }
    }
    if (user_slots > 1048576) return;

    if (!cfg_build(c)) return;
    ZeroCCCFG *cfg = &c->ir.cfg;
    int nb = cfg->block_count;
    if (nb <= 0) return;

    ExtCtx x = {
        .c = c, .instrs = instrs, .count = count,
        .user_slots = user_slots, .slots = user_slots + 16,
        .ptr_size = zc_target_ptr_size(c),
        .load32_sign = (c->tgt.isa == ISA_RISCV64),
    };
    if ((size_t)nb > (size_t)32 * 1024 * 1024 / x.slots) return;

    uint8_t *in_state = (uint8_t *)calloc((size_t)nb, x.slots);
    uint8_t *out_state = (uint8_t *)calloc((size_t)nb, x.slots);
    uint8_t *cur = (uint8_t *)malloc(x.slots);
    uint8_t *meet = (uint8_t *)malloc(x.slots);
    int *queue = (int *)malloc(sizeof(int) * ((size_t)nb + 1));
    uint8_t *in_queue = (uint8_t *)calloc((size_t)nb, 1);
    uint8_t *processed = (uint8_t *)calloc((size_t)nb, 1);
    if (!in_state || !out_state || !cur || !meet || !queue || !in_queue || !processed)
        goto done;

    /* Worklist fixpoint.  A predecessor that has not been processed
     * yet contributes no constraint (top); once processed it is
     * intersected in, so the converged state is the meet over all
     * paths.  Entry in-state is empty: parameters and the return
     * register arrive with unknown upper bits. */
    int qh = 0, qt = 0;
    for (int b = 0; b < nb; b++) {
        if (!cfg->blocks[b].reachable) continue;
        queue[qt++] = b;
        in_queue[b] = 1;
    }
    long budget = 64L * (nb + (long)count) + 1024;
    while (qh != qt) {
        if (--budget < 0) goto done; /* no convergence: rewrite nothing */
        int b = queue[qh];
        qh = (qh + 1) % (nb + 1);
        in_queue[b] = 0;
        ZeroCCBlock *blk = &cfg->blocks[b];

        if (b != 0) {
            int have_pred = 0;
            memset(meet, EXT_ALL, x.slots);
            for (int p = 0; p < blk->pred_count; p++) {
                int pred = blk->preds[p];
                if (!processed[pred]) continue;
                have_pred = 1;
                const uint8_t *po = out_state + (size_t)pred * x.slots;
                for (size_t s = 0; s < x.slots; s++) meet[s] &= po[s];
            }
            if (!have_pred) memset(meet, 0, x.slots);
            uint8_t *bin = in_state + (size_t)b * x.slots;
            if (memcmp(bin, meet, x.slots) != 0)
                memcpy(bin, meet, x.slots);
        }

        memcpy(cur, in_state + (size_t)b * x.slots, x.slots);
        for (size_t i = blk->start; i < blk->end; i++)
            ext_transfer(&x, i, cur, 0);
        /* First processing is itself a change for successors: until
         * now this block contributed no constraint to their meet, so
         * they must re-intersect even if the out-state equals the
         * zero-initialized buffer. */
        int first = !processed[b];
        processed[b] = 1;

        uint8_t *bout = out_state + (size_t)b * x.slots;
        if (first || memcmp(bout, cur, x.slots) != 0) {
            memcpy(bout, cur, x.slots);
            for (int s = 0; s < blk->succ_count; s++) {
                int succ = blk->succ[s];
                if (succ < 0 || succ >= nb || !cfg->blocks[succ].reachable)
                    continue;
                if (!in_queue[succ]) {
                    queue[qt] = succ;
                    qt = (qt + 1) % (nb + 1);
                    in_queue[succ] = 1;
                }
            }
        }
    }

    /* Rewrite with the converged in-states. */
    for (int b = 0; b < nb; b++) {
        if (!cfg->blocks[b].reachable || !processed[b]) continue;
        memcpy(cur, in_state + (size_t)b * x.slots, x.slots);
        for (size_t i = cfg->blocks[b].start; i < cfg->blocks[b].end; i++)
            ext_transfer(&x, i, cur, 1);
    }

done:
    free(in_state);
    free(out_state);
    free(cur);
    free(meet);
    free(queue);
    free(in_queue);
    free(processed);
}
