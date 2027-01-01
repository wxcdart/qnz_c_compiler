/* 32-bit call ABI layer. See abi32.h. */

#include "zero_cc/ir/lowering/abi32.h"
#include "zero_cc/isa/target_traits.h"

#define A32_CORE_REGS 4
#define RV32_CORE_REGS 8

static uint32_t a32_up(uint32_t v, uint32_t a) { return (v + a - 1) & ~(a - 1); }

static const Abi32A32PairRule a32_base_even_pair = {2, 2, 2};

/* Aligned base-PCS records and vectors use the same indivisible unit. */
const Abi32A32PairRule *abi32_a32_base_unit8_rule(void) {
    return &a32_base_even_pair;
}

static const Abi32A32PairRule *const a32_base_pairs[] = {
    [ABI32_INT64] = &a32_base_even_pair,
    [ABI32_FP64]  = &a32_base_even_pair,
};

const Abi32A32PairRule *abi32_a32_base_pair_rule(Abi32Class cls) {
    unsigned idx = (unsigned)cls;
    return idx < sizeof(a32_base_pairs) / sizeof(a32_base_pairs[0])
        ? a32_base_pairs[idx] : 0;
}

Abi32A32Pair abi32_a32_take_base_pair(const Abi32A32PairRule *rule,
                                      int *gpr, int *stack, int *core_pad) {
    int core = (int)a32_up((uint32_t)*gpr, (uint32_t)rule->core_align_words);
    if (core_pad) *core_pad = *gpr < A32_CORE_REGS ? core - *gpr : 0;
    if (core + rule->words <= A32_CORE_REGS) {
        *gpr = core + rule->words;
        return (Abi32A32Pair){ .gpr = core, .stack = -1 };
    }
    *gpr = A32_CORE_REGS;
    int first = (int)a32_up((uint32_t)*stack, (uint32_t)rule->stack_align_words);
    *stack = first + rule->words;
    return (Abi32A32Pair){ .gpr = -1, .stack = first };
}

/* AAPCS32 VFP: 'svfp' is a bit mask of the 16 single registers s0..s15 in use.
 * A float takes the lowest free single (back-filling a half left over by an
 * earlier double), a double the lowest free aligned pair. Once any floating
 * argument lands on the stack no later one may use a VFP register. */
int abi32_a32_take_vfp(uint32_t *used, unsigned lanes, unsigned align) {
    uint32_t mask = (1u << lanes) - 1;
    for (unsigned r = 0; r + lanes <= 16; r += align) {
        if (!(*used & (mask << r))) {
            *used |= mask << r;
            return (int)r;
        }
    }
    *used = 0xffff;
    return -1;
}

/* Core register candidate, shared by both ISAs: 'ncrn' is the next core
 * register, 'nreg' the number available. Words go to registers while they
 * fit; 8-byte aligned ones start on an even register. */
static void core_or_stack(Abi32Loc *l, int *ncrn, int nreg, uint32_t *nsaa,
                          uint32_t words, uint32_t align, int allow_split,
                          int close_core, int even_regs) {
    int start = *ncrn;
    if (even_regs && align == 8 && (start & 1)) start++;
    if (start + (int)words <= nreg) {
        l->kind = ABI32_LOC_CORE; l->first = start; l->nregs = (int)words;
        *ncrn = start + (int)words;
        return;
    }
    if (allow_split && start < nreg) {
        int nr = nreg - start;
        l->kind = ABI32_LOC_SPLIT; l->first = start; l->nregs = nr;
        *nsaa = a32_up(*nsaa, 4);
        l->offset = *nsaa;
        *nsaa += (words - (uint32_t)nr) * 4;
        *ncrn = nreg;
        return;
    }
    /* All of it on the stack. AAPCS32 then closes the core registers. */
    if (close_core) *ncrn = nreg;
    *nsaa = a32_up(*nsaa, align);
    l->kind = ABI32_LOC_STACK; l->first = 0; l->nregs = 0; l->offset = *nsaa;
    *nsaa += words * 4;
}

int abi32_assign(Abi32Isa isa, const Abi32Arg *args, int n, int variadic,
                 int sret, Abi32Assign *out) {
    if (n < 0 || n > ABI32_MAX_ARGS) return -1;
    int nreg = isa == ABI32_ISA_AARCH32 ? A32_CORE_REGS : RV32_CORE_REGS;
    int ncrn = sret ? 1 : 0;
    uint32_t nsaa = 0, svfp = 0;
    int close = isa == ABI32_ISA_AARCH32;
    /* AAPCS32 starts 8-byte items on an even register and never splits a
     * scalar. riscv32 (checked against riscv32-linux-musl-gcc, ilp32) packs
     * registers with no even rule and splits a doubleword scalar between a7
     * and the stack. */
    int even = close, split = !close;
    const TargetTraits *traits = zero_cc_get_target_traits(
        isa == ABI32_ISA_AARCH32 ? ISA_AARCH32 : ISA_RISCV32);
    int vfp_args = traits->vfp_arg_bank && !variadic;
    int vfp_open = vfp_args;
    for (int i = 0; i < n; i++) {
        Abi32Loc *l = &out->locs[i];
        l->kind = ABI32_LOC_CORE; l->first = 0; l->nregs = 0; l->offset = 0;
        Abi32Class cls = args[i].cls;
        if (cls == ABI32_FP32 || cls == ABI32_FP64) {
            if (vfp_open) {
                unsigned lanes = cls == ABI32_FP32 ? 1 : 2;
                int r = abi32_a32_take_vfp(&svfp, lanes, lanes);
                if (r >= 0) {
                    l->kind = cls == ABI32_FP32 ? ABI32_LOC_VFP_S : ABI32_LOC_VFP_D;
                    l->first = r / (int)lanes;
                    continue;
                }
                /* VFP registers are full: this one goes to the stack, and no
                 * later floating argument may use a VFP register again. */
                vfp_open = 0;
                uint32_t sz = cls == ABI32_FP32 ? 4 : 8;
                nsaa = a32_up(nsaa, sz);
                l->kind = ABI32_LOC_STACK; l->offset = nsaa;
                nsaa += sz;
                continue;
            }
            if (vfp_args) {
                /* VFP closed earlier by an overflow: stack, never core. */
                uint32_t sz = cls == ABI32_FP32 ? 4 : 8;
                nsaa = a32_up(nsaa, sz);
                l->kind = ABI32_LOC_STACK; l->offset = nsaa;
                nsaa += sz;
                continue;
            }
            cls = cls == ABI32_FP32 ? ABI32_INT32 : ABI32_INT64;
        }
        switch (cls) {
        case ABI32_INT32:
            core_or_stack(l, &ncrn, nreg, &nsaa, 1, 4, split, close, even);
            break;
        case ABI32_INT64:
            core_or_stack(l, &ncrn, nreg, &nsaa, 2, 8, split, close, even);
            break;
        default: {
            uint32_t words = (args[i].size + 3) / 4;
            if (words == 0) words = 1;
            uint32_t al = args[i].align >= 8 ? 8 : 4;
            /* Both ISAs split an aggregate between registers and stack. */
            core_or_stack(l, &ncrn, nreg, &nsaa, words, al, 1, close, even);
            break;
        }
        }
    }
    out->stack_bytes = a32_up(nsaa, 8);
    out->ncore_used = ncrn;
    return 0;
}

Abi32Ret abi32_ret(Abi32RetIn in) {
    Abi32Ret r = { ABI32_RET_CORE, 1, 0, 0, 0 };
    int a32 = in.isa == ABI32_ISA_AARCH32;
    /* AAPCS32 variadic callees return under the base PCS (core/sret);
     * RISC-V psABI return placement does not change for variadic. */
    int base = a32 && in.variadic;
    switch (in.cls) {
    case ABI32_RCLS_VOID: r.kind = ABI32_RET_VOID; r.nwords = 0; break;
    case ABI32_RCLS_INT32: break;
    case ABI32_RCLS_INT64: r.nwords = 2; break;
    case ABI32_RCLS_FP32:
        if (!base) { r.kind = ABI32_RET_FP; r.fp_lanes = 1; r.lane_bytes = 4; r.packed = a32; }
        break;
    case ABI32_RCLS_FP64:
        if (!base) { r.kind = ABI32_RET_FP; r.fp_lanes = 1; r.lane_bytes = 8; }
        else r.nwords = 2;
        break;
    case ABI32_RCLS_COMPLEX_FP32:
    case ABI32_RCLS_COMPLEX_FP64: {
        uint32_t elem = in.cls == ABI32_RCLS_COMPLEX_FP32 ? 4 : 8;
        if (base) { r.kind = ABI32_RET_SRET; r.nwords = 0; }
        else {
            r.kind = ABI32_RET_FP; r.fp_lanes = 2;
            r.lane_bytes = (int)elem; r.packed = a32 && elem == 4;
        }
        break;
    }
    case ABI32_RCLS_HFA:
        if (a32) {
            if (base || in.leaves > 4) { r.kind = ABI32_RET_SRET; r.nwords = 0; }
            else {
                r.kind = ABI32_RET_FP; r.fp_lanes = (int)in.leaves;
                r.lane_bytes = (int)in.elem_bytes;
                r.packed = in.elem_bytes == 4;
            }
        } else if (in.leaves == 2) {
            r.kind = ABI32_RET_FP; r.fp_lanes = 2;
            r.lane_bytes = (int)in.elem_bytes;
        } else if (in.leaves == 1) {
            /* Named residual (1022): single-leaf FP struct keeps the
             * integer convention in the product today. */
            r.nwords = (int)((in.elem_bytes + 3) / 4);
        } else { r.kind = ABI32_RET_SRET; r.nwords = 0; }
        break;
    case ABI32_RCLS_VECTOR:
        if (a32 && !base && in.size == 8) {
            r.kind = ABI32_RET_FP; r.fp_lanes = 1; r.lane_bytes = 8;
        } else if (a32 && !base && in.size == 16) {
            r.kind = ABI32_RET_FP; r.fp_lanes = 2; r.lane_bytes = 8;
        } else if (in.size <= 16 && (a32 || in.size <= 8)) {
            r.nwords = (int)((in.size + 3) / 4);
        } else { r.kind = ABI32_RET_SRET; r.nwords = 0; }
        break;
    case ABI32_RCLS_WORDS:
    default:
        if (in.size == 0) { r.kind = ABI32_RET_VOID; r.nwords = 0; }
        else if (a32 ? in.size > 4 : in.size > 8) {
            /* AAPCS32 composites above one word return via sret;
             * RISC-V32 aggregates up to two words return in a0/a1. */
            r.kind = ABI32_RET_SRET; r.nwords = 0;
        } else r.nwords = (int)((in.size + 3) / 4);
        break;
    }
    return r;
}
