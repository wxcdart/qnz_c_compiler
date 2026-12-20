/* AST Lowering - IR to Machine Code Emission */
#include "zero_cc/ir/lowering/lp64_field_disp.h"
#include "zero_cc/ir/lowering/adjacent_spill.h"
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/sve_pred_emit.h"
#include "zero_cc/dwarf/dwarf.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/isa/isa_backend_avx512.h"
#include "zero_cc/isa/isa_backend_int128.h"
#include "zero_cc/isa/isa_backend_rvv.h"
#include "zero_cc/isa/isa_backend_simd128.h"
#include "zero_cc/isa/isa_backend_simd256.h"
#include "zero_cc/isa/isa_backend_sve.h"
#include "zero_cc/ir/lowering/mc/internal.h"

/* Emit function prologue directly (without IR instruction) */
void emit_prologue_mc(ZeroCCCompiler *c, size_t frame_size) {
    /* Use the backend's emit_prologue function */
    if (BE(c)->core.emit_prologue) {
        BE(c)->core.emit_prologue(c, frame_size, 0);
    }
    if (c->lowering.has_stack_protector && BE(c)->core.emit_stack_guard_init) {
        BE(c)->core.emit_stack_guard_init(c, c->lowering.canary_stack_off);
    }
    /* Sprint 99: snapshot the body-time SP (after frame setup, before any
     * VLA adjustment) for nonlocal-goto pair marshalling. */
    if (c->lowering.sp_snap_off > 0 && BE(c)->core.emit_store) {
        int32_t sd = zero_cc_frame_disp(c, -c->lowering.sp_snap_off);
        BE(c)->core.emit_store(c, BE(c)->sp_reg, zero_cc_frame_base_reg(c), sd);
        /* Frame-pointer-omitted functions never touch the FP register,
         * so here it still holds the caller's (entry-time) value. Keep it:
         * a nonlocal-goto landing point must re-establish that value after
         * the foreign jump overwrites the register with the target anchor,
         * otherwise the caller's frame pointer is clobbered when this
         * function returns (the OFP epilogue has no `leave`). */
        if (c->lowering.fp_snap_off > 0 && c->lowering.omit_frame_pointer) {
            int32_t fd = zero_cc_frame_disp(c, -c->lowering.fp_snap_off);
            BE(c)->core.emit_store(c, BE(c)->fp_reg, zero_cc_frame_base_reg(c), fd);
        }
    }
    /* Save used callee-saved GPRs in the prologue before function body executes */
    uint32_t mask = c->regalloc.used_callee_saved_gpr_mask;
    if (mask && BE(c)->conv && BE(c)->conv->callee_saved_gpr && BE(c)->core.emit_store) {
        const int *callee_regs = BE(c)->conv->callee_saved_gpr;
        const int32_t *slot_offsets = BE(c)->conv->callee_save_slot_offsets;
        int count = BE(c)->conv->callee_saved_gpr_count;
        for (int i = 0; i < count; i++) {
            int reg = callee_regs[i];
            if ((mask >> reg) & 1u) {
                int32_t slot = slot_offsets ? slot_offsets[i] : (8 + (i * 8));
                BE(c)->core.emit_store(c, reg, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot));
            }
        }
    }
}

typedef struct {
    bool *defined;
    size_t *offsets;
    size_t **patches;
    size_t *patch_counts;
    size_t *patch_caps;
    size_t count;
} MCLabelPatchState;

void zc_mc_record_or_patch_label(ZeroCCCompiler *c, size_t patch_pos, uint16_t label_idx) {
    MCLabelPatchState *ls = (MCLabelPatchState *)c->mc_label_state;
    if (!ls || label_idx >= ls->count) return;
    if (ls->defined[label_idx]) {
        BE(c)->simd128->patch_jmp(c, patch_pos, ls->offsets[label_idx]);
    } else {
        if (ls->patch_counts[label_idx] >= ls->patch_caps[label_idx]) {
            size_t new_cap = ls->patch_caps[label_idx] ? ls->patch_caps[label_idx] * 2 : 4;
            size_t *new_patches = (size_t *)realloc(ls->patches[label_idx], new_cap * sizeof(size_t));
            if (new_patches) {
                ls->patches[label_idx] = new_patches;
                ls->patch_caps[label_idx] = new_cap;
            }
        }
        if (ls->patches[label_idx] && ls->patch_counts[label_idx] < ls->patch_caps[label_idx]) {
            ls->patches[label_idx][ls->patch_counts[label_idx]++] = patch_pos;
        }
    }
}

/* zero_san -fsanitize-trap (Sprint 167): the report block emitted on the
 * trap path of an x86-64 OP_OVF_TRAP site - the checked value (in `phys`),
 * the op code and the check width go into the ABI arg registers (rdi/rsi/
 * rdx), then `call __zerocsan_report`; the bare ud2 after the call keeps
 * the per-ISA trap signal. The block sits PAST the skip branch, so the fast
 * path is byte-identical to the no-report codegen. `phys` is never clobbered
 * by the check (OF flag / sign-extension round-trip read it), and the value
 * move comes first because `phys` may be rdi/rsi/rdx itself, which the
 * immediate moves below write. */
static void x86mc_emit_san_report_block(ZeroCCCompiler *c, int phys, int width, int op) {
    if (phys != 2) {  /* rdx */
        uint8_t rex = 0x48 | ((phys >= 8) ? 0x01 : 0);
        me_emit_u8(c, rex);
        me_emit_u8(c, 0x89);
        /* mov rdx, phys: 0x89 is `mov r/m, reg` - REG=source (phys),
         * R/M=destination (rdx=2). REX.R extends the reg field. */
        me_emit_u8(c, 0xC0 | ((phys & 7) << 3) | 2);
    }
    /* `mov edi, imm32` (BF) / `mov esi, imm32` (BE) WITHOUT a REX prefix:
     * in 64-bit mode the REX.W form is a 10-byte `movabs imm64`, while the
     * 32-bit form writes the low dword and zero-extends the whole
     * register (exactly what the report's %u/%d reads need - a byte move
     * like `mov dil,ib` would leave bits 8-31 stale). */
    me_emit_u8(c, 0xBF);                                /* mov edi, imm32 */
    me_emit_u32(c, (uint32_t)(int32_t)op);
    me_emit_u8(c, 0xBE);                                /* mov esi, imm32 */
    me_emit_u32(c, (uint32_t)(int32_t)width);
    BE(c)->core.emit_call(c, "__zerocsan_report");
}

/* jcc rel8 (placeholder) + optional report block + ud2, then backpatch the
 * rel8 displacement to span the whole block (rel8 range check included -
 * the block is ~25-31 bytes, well inside). */
void x86mc_emit_san_check_branch(ZeroCCCompiler *c, uint8_t jcc,
                                        int phys, int width, int op) {
    me_emit_u8(c, jcc);
    size_t dp = me_get_offset(c);
    me_emit_u8(c, 0x02);  /* displacement placeholder (trap-only size) */
    if (c->opts.sanitize_report) x86mc_emit_san_report_block(c, phys, width, op);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x0B);  /* ud2 */
    int32_t d = (int32_t)(me_get_offset(c) - (dp + 1));
    if (d < -128 || d > 127) {
        fprintf(stderr, "zerocc: internal: zero_san report block exceeds rel8 range\n");
        abort();
    }
    c->out.text_section.data[dp] = (uint8_t)(int8_t)d;
}

/* Emit machine code from IR with allocated registers */
void emit_ir_to_machine_code(ZeroCCCompiler *c, int32_t spill_base_offset) {
    const Instr *instrs = ir_get_buffer(c);
    size_t count = ir_get_count(c);
    c->lowering.fn_dirty_upper = ir_buffer_dirties_upper(instrs, count);
    size_t label_count = c->ir.next_label;
    bool *label_defined = label_count ? (bool *)calloc(label_count, sizeof(bool)) : NULL;
    size_t *label_offsets = label_count ? (size_t *)calloc(label_count, sizeof(size_t)) : NULL;
    size_t **label_patches = label_count ? (size_t **)calloc(label_count, sizeof(size_t *)) : NULL;
    size_t *label_patch_counts = label_count ? (size_t *)calloc(label_count, sizeof(size_t)) : NULL;
    size_t *label_patch_caps = label_count ? (size_t *)calloc(label_count, sizeof(size_t)) : NULL;
    int call_idx = 0;

    MCLabelPatchState ls = {
        .defined = label_defined,
        .offsets = label_offsets,
        .patches = label_patches,
        .patch_counts = label_patch_counts,
        .patch_caps = label_patch_caps,
        .count = label_count,
    };
    c->mc_label_state = &ls;
    ZcAdjacentSpill written = {0};
    for (size_t i = 0; i < count; i++) {
        ZcAdjacentSpill previous = written;
        written.valid = false;
        const Instr *instr = &instrs[i];
        if (i + 1 < count && zc_a64_struct_ldp(c, instr, instr + 1, NULL)) { ++i; continue; }
        if (instr->op == OP_DEAD || instr->op == OP_NOP ||
            instr->op == OP_CALL_ARG || instr->op == OP_CALL_FPSLOT ||
            instr->op == OP_CALL_RANGE || instr->op == OP_ASM_ARG ||
            instr->op == OP_ASM_LABEL) {
            continue;
        }

        if (c->dwarf.enabled && instr->line > 0) {
            zero_cc_dwarf_add_line(c, me_get_offset(c), instr->line, instr->col, true);
        }

        /* Sprint 136, Phase 2: integrated inline assembler for machine code */
        if (instr->op == OP_ASM) {
            if (BE(c)->core.emit_inline_asm_mc) {
                BE(c)->core.emit_inline_asm_mc(c, i);
            }
            continue;
        }

        int phys_dst = (instr->temp_dest== TEMP_NONE) ? BE(c)->fp_reg : regalloc_get_reg_for_temp(&c->regalloc, instr->temp_dest);
        int phys_src1 = (instr->temp_src1== TEMP_NONE) ? BE(c)->fp_reg : regalloc_get_reg_for_temp(&c->regalloc, instr->temp_src1);
        int phys_src2 = (instr->temp_src2== TEMP_NONE) ? BE(c)->fp_reg : regalloc_get_reg_for_temp(&c->regalloc, instr->temp_src2);

        /* Check for spilled temps that need reloading / storing.
         * OP_CALL / OP_SYSCALL / OP_CLONE pack arg_count in temp_dest and resolve their
         * argument temps themselves (from the side table). */
        int spill_src1 = (instr->op == OP_CALL || instr->op == OP_SYSCALL || instr->op == OP_CLONE || ir_is_pair_jcond(instr)) ? -1 : regalloc_get_spill_slot_for_temp(&c->regalloc, instr->temp_src1);
        int spill_src2 = (instr->op == OP_CALL || instr->op == OP_SYSCALL || instr->op == OP_CLONE || ir_is_pair_jcond(instr)) ? -1 : regalloc_get_spill_slot_for_temp(&c->regalloc, instr->temp_src2);
        int spill_dst  = (instr->op == OP_CALL || instr->op == OP_SYSCALL || instr->op == OP_CLONE) ? -1 : regalloc_get_spill_slot_for_temp(&c->regalloc, instr->temp_dest);

        /* Sprint 574: 128-bit CAS bypasses the generic spill reloads
         * (they clobber pair halves); the backend sequence takes each
         * operand from its home, register pair or spill slot. */
        if (instr->op == OP_ATOMIC_CMPXCHG && instr->imm == 16 &&
            BE(c)->core.emit_atomic_cmpxchg128) {
            int32_t sbo = c->regalloc.spill_base_offset;
            uint32_t exp_t = (uint32_t)instr->imm64;
            int spill_exp = exp_t == TEMP_NONE ? -1
                : regalloc_get_spill_slot_for_temp(&c->regalloc, (int)exp_t);
            BE(c)->core.emit_atomic_cmpxchg128(c,
                phys_dst, regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_dest),
                phys_src1,
                exp_t == TEMP_NONE ? BE(c)->fp_reg
                    : regalloc_get_reg_for_temp(&c->regalloc, (int)exp_t),
                exp_t == TEMP_NONE ? BE(c)->fp_reg
                    : regalloc_get_reg_hi_for_temp(&c->regalloc, (int)exp_t),
                phys_src2, regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_src2),
                spill_dst >= 0 ? zero_cc_frame_disp(c, -(sbo + (spill_dst + 1) * 8)) : INT32_MAX,
                spill_src1 >= 0 ? zero_cc_frame_disp(c, -(sbo + (spill_src1 + 1) * 8)) : INT32_MAX,
                spill_exp >= 0 ? zero_cc_frame_disp(c, -(sbo + (spill_exp + 1) * 8)) : INT32_MAX,
                spill_src2 >= 0 ? zero_cc_frame_disp(c, -(sbo + (spill_src2 + 1) * 8)) : INT32_MAX);
            continue;
        }

        /* --- 128-bit (GPR128) spill handling (Sprint 109 GPR128 spill fix) ---
         * A spilled REG_CLASS_GPR128 temp must reload BOTH halves (slot and
         * slot+8) into a reserved (lo,hi) scratch pair, and a spilled dst must
         * store BOTH halves back. The scratch pairs are reserved (excluded from the
         * 64-bit and GPR128 value pools) so they never hold a live value. Assignment
         * order: src1 -> pair0, src2 -> pair1, dst -> pair0 if free else pair1, else
         * reuse src1's pair in-place (the 128-bit emits tolerate d==a aliasing). */
        bool op128 = (instr->op == OP_ADD128 || instr->op == OP_SUB128 ||
                      instr->op == OP_MUL128 || instr->op == OP_AND128 ||
                      instr->op == OP_OR128  || instr->op == OP_XOR128 ||
                      instr->op == OP_NOT128 || instr->op == OP_NEG128 ||
                      instr->op == OP_MOV128 || instr->op == OP_MOV128_IMM ||
                      instr->op == OP_ZEXT64_128 || instr->op == OP_SEXT64_128 ||
                      instr->op == OP_SHL128 || instr->op == OP_SHR128 ||
                      instr->op == OP_SAR128 ||
                      instr->op == OP_LO128 || instr->op == OP_HI128 ||
                      instr->op == OP_MK128 || instr->op == OP_CMP128 ||
                      instr->op == OP_LOAD128 || instr->op == OP_VOLATILE_LOAD128 || instr->op == OP_STORE128 ||
                      instr->op == OP_TRUNC128_64);
        /* Some 128-bit ops take operands that are SEMANTICALLY 64-bit even when
         * the temp was class-widened to GPR128: MK128's two 64-bit halves, the
         * shift COUNT (src2) of SHL128/SHR128/SAR128, the 64-bit source of
         * ZEXT64_128/SEXT64_128, and the BASE POINTER of LOAD128/STORE128. The
         * 128-bit vs 64-bit spill handling is decided from the op's operand
         * SEMANTICS, not the temp's class: a reused temp id carries ONE merged
         * interval whose class is last-write-wins, so a 64-bit pointer can wear
         * a stale REG_CLASS_GPR128 (and vice versa). Reading a widened temp's
         * hi spill slot (never written by a 64-bit producer such as MOV_IMM / a
         * 64-bit store-back) would feed stale stack garbage into the emit, and
         * skipping a 64-bit base reload because the base "looks 128-bit" stores
         * through a placeholder register (segfault). (Sprint 109.) */
        bool d_is_128 = op128 && !
            (instr->op == OP_LO128 || instr->op == OP_HI128 || instr->op == OP_TRUNC128_64);
        bool s1_is_128 = instr->op == OP_ADD128 || instr->op == OP_SUB128 ||
            instr->op == OP_MUL128 || instr->op == OP_AND128 ||
            instr->op == OP_OR128  || instr->op == OP_XOR128 ||
            instr->op == OP_NOT128 || instr->op == OP_NEG128 ||
            instr->op == OP_MOV128 || instr->op == OP_SHL128 ||
            instr->op == OP_SHR128 || instr->op == OP_SAR128 ||
            instr->op == OP_LO128  || instr->op == OP_HI128 ||
            instr->op == OP_CMP128 || instr->op == OP_STORE128 ||
            instr->op == OP_TRUNC128_64;
        bool s2_is_128 = instr->op == OP_ADD128 || instr->op == OP_SUB128 ||
            instr->op == OP_MUL128 || instr->op == OP_AND128 ||
            instr->op == OP_OR128  || instr->op == OP_XOR128 ||
            instr->op == OP_CMP128;
        bool d128_sp = d_is_128 && spill_dst >= 0;
        bool s128_sp = op128 && s1_is_128 && spill_src1 >= 0;
        bool s228_sp = op128 && s2_is_128 && spill_src2 >= 0;
        int g128_np = BE(c)->g128_scratch_pair_count;
        int pair_s1 = -1, pair_s2 = -1, pair_dst = -1;
        if (s128_sp && g128_np > 0) pair_s1 = 0;
        if (s228_sp && g128_np > 1) pair_s2 = 1;
        if (d128_sp) {
            if (g128_np > 0 && pair_s1 < 0) pair_dst = 0;
            else if (g128_np > 1 && pair_s2 < 0) pair_dst = 1;
            else pair_dst = pair_s1;  /* all three spilled: in-place into src1's pair */
        }
        int g128_dlo = phys_dst, g128_dhi = regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_dest);
        int g128_s1lo = phys_src1, g128_s1hi = regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_src1);
        int g128_s2lo = phys_src2, g128_s2hi = regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_src2);
        /* MUL128 with the dst AND both sources spilled: no register pair can
         * hold all three values, and d may not alias a source (MUL128 writes
         * d partway through the sequence). Compute directly between the
         * spill slots using the backend's scratch-only sequence. (Sprint 109
         * all-spilled MUL128 fix: the pair logic below would leave src2
         * unloaded and force d==src1 in-place, both of which miscompile.) */
        if (instr->op == OP_MUL128 && d128_sp && s128_sp && s228_sp &&
            (BE(c)->int128 && BE(c)->int128->emit_mul128_spilled)) {
            int32_t off_d = spill_base_offset + (spill_dst + 1) * 8;
            int32_t off_a = spill_base_offset + (spill_src1 + 1) * 8;
            int32_t off_b = spill_base_offset + (spill_src2 + 1) * 8;
            BE(c)->int128->emit_mul128_spilled(c,
                zero_cc_frame_disp(c, -off_d), zero_cc_frame_disp(c, -off_d - 8),
                zero_cc_frame_disp(c, -off_a), zero_cc_frame_disp(c, -off_a - 8),
                zero_cc_frame_disp(c, -off_b), zero_cc_frame_disp(c, -off_b - 8));
            continue;  /* operands and result are all in frame slots already */
        }
        /* MUL128 with a MIX of spilled/register operands on a 1-scratch-pair
         * ISA (Sprint 109): the pair logic below cannot express these (it
         * would leave a source unloaded or force an unsafe d==source alias
         * for mul). Each operand keeps its natural home (register pair or
         * spill slot); the backend sequence handles every reg/mem mix. */
        if (instr->op == OP_MUL128 && g128_np <= 1 &&
            (d128_sp || s128_sp || s228_sp) &&
            !(d128_sp && s128_sp && s228_sp) &&
            (BE(c)->int128 && BE(c)->int128->emit_mul128_mixed)) {
            int32_t off_d = spill_base_offset + (spill_dst + 1) * 8;
            int32_t off_a = spill_base_offset + (spill_src1 + 1) * 8;
            int32_t off_b = spill_base_offset + (spill_src2 + 1) * 8;
            int d_lo = phys_dst, d_hi = regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_dest);
            int a_lo = phys_src1, a_hi = regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_src1);
            int b_lo = phys_src2, b_hi = regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_src2);
            BE(c)->int128->emit_mul128_mixed(c,
                d128_sp ? 1 : 0,
                d128_sp ? (int)zero_cc_frame_disp(c, -off_d) : d_lo,
                d128_sp ? (int)zero_cc_frame_disp(c, -off_d - 8) : d_hi,
                s128_sp ? 1 : 0,
                s128_sp ? (int)zero_cc_frame_disp(c, -off_a) : a_lo,
                s128_sp ? (int)zero_cc_frame_disp(c, -off_a - 8) : a_hi,
                s228_sp ? 1 : 0,
                s228_sp ? (int)zero_cc_frame_disp(c, -off_b) : b_lo,
                s228_sp ? (int)zero_cc_frame_disp(c, -off_b - 8) : b_hi);
            continue;
        }
        /* STORE128 with BOTH the 128-bit value and the 64-bit base spilled:
         * the generic 64-bit base reload targets scratch_reg2, which on
         * x86-64 (r11) and RISC-V (t1) IS the high/low half of the GPR128
         * pair the value is reloaded into - the base reload would clobber
         * the value half before the store. Stream instead: hold the base in
         * one scratch and move each value half from its slot with the other.
         * (Sprint 109: caught by int128_arith under register pressure -
         * the stored hi half was the base address itself.) */
        if (instr->op == OP_STORE128 && s128_sp && spill_src2 >= 0) {
            int32_t off_v = spill_base_offset + (spill_src1 + 1) * 8;
            int32_t off_b = spill_base_offset + (spill_src2 + 1) * 8;
            int base_r = BE(c)->scratch_reg2, tmp_r = BE(c)->scratch_reg1;
            BE(c)->core.emit_load(c, base_r, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_b));
            BE(c)->core.emit_load(c, tmp_r, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_v));
            BE(c)->core.emit_store(c, tmp_r, base_r, 0);
            BE(c)->core.emit_load(c, tmp_r, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_v - 8));
            BE(c)->core.emit_store(c, tmp_r, base_r, 8);
            continue;  /* result is in memory; nothing to store back */
        }
        /* MK128 with a spilled 128-bit dst: the 64-bit src reloads target
         * scratch_reg1/scratch_reg2, which alias the GPR128 dst pair's
         * halves (x86-64 r10/r11, RISC-V t1) - the half moves then become
         * self-moves and the dst keeps stale slot contents. Stream each
         * half straight from its home (register or slot) into the dst
         * slots instead. (Sprint 109.) */
        if (instr->op == OP_MK128 && d128_sp) {
            int32_t off_d = spill_base_offset + (spill_dst + 1) * 8;
            int tmp = BE(c)->scratch_reg1;
            if (spill_src1 >= 0) {
                int32_t off_s1 = spill_base_offset + (spill_src1 + 1) * 8;
                BE(c)->core.emit_load(c, tmp, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_s1));
            }
            BE(c)->core.emit_store(c, spill_src1 >= 0 ? tmp : phys_src1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_d));
            if (spill_src2 >= 0) {
                int32_t off_s2 = spill_base_offset + (spill_src2 + 1) * 8;
                BE(c)->core.emit_load(c, tmp, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_s2));
            }
            BE(c)->core.emit_store(c, spill_src2 >= 0 ? tmp : phys_src2, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_d - 8));
            continue;
        }
        /* The 5 two-step 128-bit emits (x86-64: `mov d, a; alu d, b`) are NOT
         * d==b alias-safe: the initial mov clobbers b before the alu reads it.
         * When BOTH the dst and src2 are spilled on a 1-scratch-pair ISA,
         * compute directly between frame slots (a = src1, register or slot).
         * (Sprint 109: this case previously left src2 holding a dead
         * placeholder register.) */
        if ((instr->op == OP_ADD128 || instr->op == OP_SUB128 ||
             instr->op == OP_AND128 || instr->op == OP_OR128 ||
             instr->op == OP_XOR128) &&
            d128_sp && s228_sp && g128_np <= 1 &&
            (BE(c)->int128 && BE(c)->int128->emit_bin128_sp)) {
            int32_t off_d = spill_base_offset + (spill_dst + 1) * 8;
            int32_t off_a = spill_base_offset + (spill_src1 + 1) * 8;
            int32_t off_b = spill_base_offset + (spill_src2 + 1) * 8;
            BE(c)->int128->emit_bin128_sp(c, (int)instr->op,
                s128_sp ? 1 : 0,
                s128_sp ? (int)zero_cc_frame_disp(c, -off_a)
                        : phys_src1,
                s128_sp ? (int)zero_cc_frame_disp(c, -off_a - 8)
                        : regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_src1),
                zero_cc_frame_disp(c, -off_b), zero_cc_frame_disp(c, -off_b - 8),
                zero_cc_frame_disp(c, -off_d), zero_cc_frame_disp(c, -off_d - 8));
            continue;
        }
        if (s128_sp && pair_s1 >= 0) {
            int32_t off = spill_base_offset + (spill_src1 + 1) * 8;
            if (BE(c)->core.emit_load) {
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_lo[pair_s1], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off));
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_hi[pair_s1], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off - 8));
            }
            g128_s1lo = BE(c)->g128_scratch_lo[pair_s1];
            g128_s1hi = BE(c)->g128_scratch_hi[pair_s1];
        }
        if (s228_sp && pair_s2 >= 0) {
            int32_t off = spill_base_offset + (spill_src2 + 1) * 8;
            if (BE(c)->core.emit_load) {
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_lo[pair_s2], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off));
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_hi[pair_s2], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off - 8));
            }
            g128_s2lo = BE(c)->g128_scratch_lo[pair_s2];
            g128_s2hi = BE(c)->g128_scratch_hi[pair_s2];
        } else if (s228_sp && !d128_sp && g128_np <= 1 && pair_s2 < 0 &&
                   (instr->op == OP_ADD128 || instr->op == OP_SUB128 ||
                    instr->op == OP_AND128 || instr->op == OP_OR128 ||
                    instr->op == OP_XOR128)) {
            /* 1-pair ISA, dst register-resident, src2 spilled: the two-step
             * emits are d==b unsafe, so src2 goes to pair0 instead of the dst
             * pair. If src1 is also spilled it owns pair0, so relocate src1
             * into the dst's register pair (d==a IS safe: the initial mov is
             * skipped and every source read precedes the destination write).
             * (Sprint 109: the old in-place d==b fallback miscompiled here.) */
            int32_t off = spill_base_offset + (spill_src2 + 1) * 8;
            if (spill_src1 < 0) {
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_lo[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off));
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_hi[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off - 8));
                g128_s2lo = BE(c)->g128_scratch_lo[0];
                g128_s2hi = BE(c)->g128_scratch_hi[0];
            } else {
                int dhi_r = regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_dest);
                int32_t off_s1 = spill_base_offset + (spill_src1 + 1) * 8;
                BE(c)->core.emit_load(c, phys_dst, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_s1));
                BE(c)->core.emit_load(c, dhi_r, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_s1 - 8));
                g128_s1lo = phys_dst;
                g128_s1hi = dhi_r;
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_lo[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off));
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_hi[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off - 8));
                g128_s2lo = BE(c)->g128_scratch_lo[0];
                g128_s2hi = BE(c)->g128_scratch_hi[0];
            }
        } else if (s228_sp && !d128_sp && pair_s1 < 0 && spill_src1 < 0 && g128_np > 0) {
            /* 1-pair ISA (x86-64) fallback for the remaining ops (MUL128,
             * CMP128): src2 is a spilled GPR128 but pair1 does not exist.
             * Reload it into pair0, which is safe when src1 is fully
             * register-resident (it needs no scratch, and its pool registers
             * can never be the pair0 scratches). */
            int32_t off = spill_base_offset + (spill_src2 + 1) * 8;
            if (BE(c)->core.emit_load) {
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_lo[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off));
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_hi[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off - 8));
            }
            g128_s2lo = BE(c)->g128_scratch_lo[0];
            g128_s2hi = BE(c)->g128_scratch_hi[0];
        }
        if (d128_sp) {
            if (pair_dst >= 0 && pair_dst != pair_s1) {
                g128_dlo = BE(c)->g128_scratch_lo[pair_dst];
                g128_dhi = BE(c)->g128_scratch_hi[pair_dst];
            } else if (pair_dst == pair_s1) {
                g128_dlo = g128_s1lo; g128_dhi = g128_s1hi;  /* in-place */
            }
        }
        if (op128) {
            phys_dst = g128_dlo; phys_src1 = g128_s1lo; phys_src2 = g128_s2lo;
        }

        /* --- 64-bit (GPR64) spill handling (Sprint 170 rv32 i64) ---
         * A spilled REG_CLASS_GPR64 temp is ONE 8-byte slot (lo at
         * slot*8, hi at slot*8+4). Spilled pair operands reload into the
         * reserved (lo,hi) scratch pairs (on rv32 the GPR128 slots: (t1,t3),
         * (t4,t6) - no 128-bit values exist there), a spilled dst stores
         * back from its pair. Assignment order mirrors the 128-bit block:
         * src1 -> pair0, src2 -> pair1, dst -> pair0 if free else pair1,
         * else in-place into src1's pair (the pair emitters are alias-safe
         * for d==a/d==b). 32-bit operands of a pair op (shift counts, load/
         * store base addresses) take the generic reload below - except a
         * 64-bit shift count, which must go to scratch_reg1 (t0) whenever a
         * pair scratch is in use, because the generic src2 target
         * (scratch_reg2 = t1) IS pair0's low half. */
        bool op64 = (instr->op == OP_ADD64 || instr->op == OP_SUB64 ||
                     instr->op == OP_MUL64 || instr->op == OP_AND64 ||
                     instr->op == OP_OR64  || instr->op == OP_XOR64 ||
                     instr->op == OP_NOT64 || instr->op == OP_NEG64 ||
                     instr->op == OP_SHL64 || instr->op == OP_SHR64 ||
                     instr->op == OP_SAR64 || instr->op == OP_CMP64 ||
                     instr->op == OP_MOV64 || instr->op == OP_LOAD64 ||
                     instr->op == OP_STORE64 || instr->op == OP_MOV64_IMM ||
                     instr->op == OP_ZEXT32_64 || instr->op == OP_SEXT32_64 ||
                     instr->op == OP_TRUNC64_32 ||
                     instr->op == OP_HI64 || instr->op == OP_MK64 ||
                     instr->op == OP_DIV64 || instr->op == OP_MOD64 ||
                     instr->op == OP_UDIV64 || instr->op == OP_UMOD64 ||
                     (c->tgt.isa == ISA_RISCV32 && instr->op == OP_OVF_TRAP && instr->width == 8));
        /* Operand widths are per-op semantics (mirrors live_range.h): the
         * shift COUNT and the load/store base are 32-bit; TRUNC64_32's dst,
         * CMP64's absence of a dst, and STORE64's absence of a dst. */
        bool d64_is = op64 && !(instr->op == OP_CMP64 || instr->op == OP_STORE64 ||
                                instr->op == OP_TRUNC64_32 || instr->op == OP_HI64 ||
                                instr->op == OP_OVF_TRAP);
        bool s1_64 = instr->op == OP_ADD64 || instr->op == OP_SUB64 ||
            instr->op == OP_MUL64 || instr->op == OP_AND64 ||
            instr->op == OP_OR64  || instr->op == OP_XOR64 ||
            instr->op == OP_NOT64 || instr->op == OP_NEG64 ||
            instr->op == OP_SHL64 || instr->op == OP_SHR64 ||
            instr->op == OP_SAR64 || instr->op == OP_CMP64 ||
            instr->op == OP_MOV64 || instr->op == OP_STORE64 ||
            instr->op == OP_TRUNC64_32 || instr->op == OP_HI64 ||
            instr->op == OP_DIV64 || instr->op == OP_MOD64 ||
            instr->op == OP_UDIV64 || instr->op == OP_UMOD64 ||
            (c->tgt.isa == ISA_RISCV32 && instr->op == OP_OVF_TRAP && instr->width == 8 &&
             instr->temp_src1 != TEMP_NONE);
        bool s2_64 = instr->op == OP_ADD64 || instr->op == OP_SUB64 ||
            instr->op == OP_MUL64 || instr->op == OP_AND64 ||
            instr->op == OP_OR64  || instr->op == OP_XOR64 ||
            instr->op == OP_CMP64 ||
            instr->op == OP_DIV64 || instr->op == OP_MOD64 ||
            instr->op == OP_UDIV64 || instr->op == OP_UMOD64 ||
            (c->tgt.isa == ISA_RISCV32 && instr->op == OP_OVF_TRAP && instr->width == 8 &&
             instr->temp_src2 != TEMP_NONE);
        bool d64_sp = d64_is && spill_dst >= 0;
        bool s164_sp = op64 && s1_64 && spill_src1 >= 0;
        bool s264_sp = op64 && s2_64 && spill_src2 >= 0;
        int g64_np = BE(c)->g128_scratch_pair_count;
        int p64_s1 = -1, p64_s2 = -1, p64_dst = -1;
        if (s164_sp && g64_np > 0) p64_s1 = 0;
        if (s264_sp) {
            if (p64_s1 < 0 && g64_np > 0) p64_s2 = 0;
            else if (g64_np > 1) p64_s2 = 1;
        }
        if (d64_sp) {
            if (g64_np > 0 && p64_s1 < 0 && p64_s2 != 0) p64_dst = 0;
            else if (g64_np > 1 && p64_s1 != 1 && p64_s2 != 1) p64_dst = 1;
            else p64_dst = p64_s1;  /* all three spilled: in-place into src1's pair */
        }
        int g64_dlo = phys_dst, g64_dhi = regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_dest);
        int g64_s1lo = phys_src1, g64_s1hi = regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_src1);
        int g64_s2lo = phys_src2, g64_s2hi = regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_src2);
        /* STORE64 with the 64-bit value AND the 32-bit base spilled: the
         * generic base reload targets scratch_reg2 (t1 on RISC-V) - pair0's
         * low half the value reloads into. Reload the base to scratch_reg1
         * (t0) instead and store straight from the value pair. (Sprint 170,
         * mirrors the STORE128 streaming case.) */
        if (instr->op == OP_STORE64 && s164_sp && spill_src2 >= 0) {
            int32_t off_v = spill_base_offset + (spill_src1 + 1) * 8;
            int32_t off_b = spill_base_offset + (spill_src2 + 1) * 8;
            int base_r = BE(c)->scratch_reg1, tmp_r = BE(c)->scratch_reg2;
            BE(c)->core.emit_load(c, base_r, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_b));
            if (g64_np > 0 && BE(c)->g128_scratch_lo[0] != base_r && BE(c)->g128_scratch_hi[0] != base_r) {
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_lo[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_v));
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_hi[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_v + 4));
                BE(c)->core.emit_store(c, BE(c)->g128_scratch_lo[0], base_r, 0);
                BE(c)->core.emit_store(c, BE(c)->g128_scratch_hi[0], base_r, 4);
            } else {
                BE(c)->core.emit_load(c, tmp_r, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_v));
                BE(c)->core.emit_store(c, tmp_r, base_r, 0);
                BE(c)->core.emit_load(c, tmp_r, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_v + 4));
                BE(c)->core.emit_store(c, tmp_r, base_r, 4);
            }
            continue;  /* result is in memory; nothing to store back */
        }
        if (instr->op == OP_MK64 && d64_sp) {
            int32_t off_d = spill_base_offset + (spill_dst + 1) * 8;
            int tmp = BE(c)->scratch_reg1;
            if (spill_src1 >= 0) {
                int32_t off_s1 = spill_base_offset + (spill_src1 + 1) * 8;
                BE(c)->core.emit_load(c, tmp, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_s1));
            }
            BE(c)->core.emit_store(c, spill_src1 >= 0 ? tmp : phys_src1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_d));
            if (spill_src2 >= 0) {
                int32_t off_s2 = spill_base_offset + (spill_src2 + 1) * 8;
                BE(c)->core.emit_load(c, tmp, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_s2));
            }
            BE(c)->core.emit_store(c, spill_src2 >= 0 ? tmp : phys_src2, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_d + 4));
            continue;
        }
        if (s164_sp && p64_s1 >= 0) {
            int32_t off = spill_base_offset + (spill_src1 + 1) * 8;
            if (BE(c)->core.emit_load) {
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_lo[p64_s1], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off));
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_hi[p64_s1], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off + 4));
            }
            g64_s1lo = BE(c)->g128_scratch_lo[p64_s1];
            g64_s1hi = BE(c)->g128_scratch_hi[p64_s1];
        }
        if (s264_sp && p64_s2 >= 0) {
            int32_t off = spill_base_offset + (spill_src2 + 1) * 8;
            if (BE(c)->core.emit_load) {
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_lo[p64_s2], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off));
                BE(c)->core.emit_load(c, BE(c)->g128_scratch_hi[p64_s2], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off + 4));
            }
            g64_s2lo = BE(c)->g128_scratch_lo[p64_s2];
            g64_s2hi = BE(c)->g128_scratch_hi[p64_s2];
        }
        if (d64_sp) {
            if (p64_dst >= 0 && p64_dst != p64_s1) {
                g64_dlo = BE(c)->g128_scratch_lo[p64_dst];
                g64_dhi = BE(c)->g128_scratch_hi[p64_dst];
            } else if (p64_dst == p64_s1) {
                g64_dlo = g64_s1lo; g64_dhi = g64_s1hi;  /* in-place */
            }
        }
        /* 64-bit shift count spilled while a pair scratch is in use: route it
         * to scratch_reg1 (t0) - the pair emitters never use t0 as an operand
         * (they use t0/t2/t5 only as carry/shift scratch AFTER reading all
         * operands), while the generic src2 target scratch_reg2 (t1) is
         * pair0's low half and would clobber the reloaded value. */
        bool sh64_cnt_sp = (instr->op == OP_SHL64 || instr->op == OP_SHR64 ||
                            instr->op == OP_SAR64) && spill_src2 >= 0 &&
                           (s164_sp || d64_sp);
        if (sh64_cnt_sp) {
            int32_t slot_off = spill_base_offset + (spill_src2 + 1) * 8;
            int cnt_reg = BE(c)->scratch_reg1;
            if (p64_s1 >= 0 && (BE(c)->g128_scratch_lo[p64_s1] == cnt_reg ||
                               BE(c)->g128_scratch_hi[p64_s1] == cnt_reg)) {
                if (g64_np > 1 && p64_s1 != 1) {
                    cnt_reg = BE(c)->g128_scratch_lo[1];
                } else if (BE(c)->scratch_reg2 != BE(c)->g128_scratch_lo[p64_s1] &&
                           BE(c)->scratch_reg2 != BE(c)->g128_scratch_hi[p64_s1]) {
                    cnt_reg = BE(c)->scratch_reg2;
                }
            }
            if (BE(c)->core.emit_load) {
                BE(c)->core.emit_load(c, cnt_reg, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off));
            }
            phys_src2 = cnt_reg;
        }
        if (op64) {
            phys_dst = g64_dlo; phys_src1 = g64_s1lo;
            if (s2_64) phys_src2 = g64_s2lo;
        }
        if (instr->op == OP_OVF_TRAP && instr->width == 8 && c->tgt.isa == ISA_RISCV32 && spill_dst >= 0) {
            int32_t off_dst = spill_base_offset + (spill_dst + 1) * 8;
            if (instr->imm == ZC_OVF_OP_SHIFT_COUNT) {
                if (BE(c)->core.emit_load) {
                    BE(c)->core.emit_load(c, BE(c)->scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_dst));
                }
                g64_dlo = BE(c)->scratch_reg1;
                phys_dst = g64_dlo;
            } else if (instr->imm == ZC_OVF_OP_DIV_ZERO || instr->imm == ZC_OVF_OP_REM_ZERO) {
                g64_dlo = BE(c)->g128_scratch_lo[0];
                g64_dhi = BE(c)->g128_scratch_hi[0];
                if (BE(c)->core.emit_load) {
                    BE(c)->core.emit_load(c, g64_dlo, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_dst));
                    BE(c)->core.emit_load(c, g64_dhi, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_dst + 4));
                }
                phys_dst = g64_dlo;
            } else {
                if (BE(c)->core.emit_load) {
                    BE(c)->core.emit_load(c, BE(c)->scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_dst + 4));
                }
                g64_dhi = BE(c)->scratch_reg1;
            }
        }

        /* Reload scalar/FP spills into their scratches; wide pairs were handled above. */
        if (spill_src1 >= 0 && !s128_sp && !s164_sp) {
            int32_t slot_off = spill_base_offset + (spill_src1 + 1) * 8;
            RegClass rc = regalloc_get_class_for_temp(&c->regalloc, instr->temp_src1);
            if (rc == REG_CLASS_VEC) {
                /* A VEC temp reserves spill slots (S, S+1); its 16-byte
                 * home is the block [-(slot_off+8), -(slot_off+8)+16) -
                 * the same layout as the GPR128 pair (second half at
                 * -slot_off-8). Accessing at -slot_off instead would
                 * overwrite slot S-1, another temp's home. */
                if ((BE(c)->simd128 && BE(c)->simd128->emit_vload)) {
                    BE(c)->simd128->emit_vload(c, BE(c)->fp_scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -(slot_off + 8)));
                }
                phys_src1 = BE(c)->fp_scratch_reg1;
            } else if (rc == REG_CLASS_XMM) {
                if (BE(c)->core.emit_load_fp) {
                    BE(c)->core.emit_load_fp(c, BE(c)->fp_scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off));
                }
                phys_src1 = BE(c)->fp_scratch_reg1;
            } else {
                if (BE(c)->core.emit_load)
                    zc_adjacent_spill_load(c, previous, instr, rc, spill_src1, spill_src2, -slot_off, NULL);
                phys_src1 = BE(c)->scratch_reg1;
            }
        }
        if (spill_src2 >= 0 && !s228_sp && !s264_sp && !sh64_cnt_sp) {
            int32_t slot_off = spill_base_offset + (spill_src2 + 1) * 8;
            RegClass rc = regalloc_get_class_for_temp(&c->regalloc, instr->temp_src2);
            if (rc == REG_CLASS_VEC) {
                /* 16-byte home covers slots (S, S+1): see src1 reload. */
                if ((BE(c)->simd128 && BE(c)->simd128->emit_vload)) {
                    BE(c)->simd128->emit_vload(c, BE(c)->fp_scratch_reg2, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -(slot_off + 8)));
                }
                phys_src2 = BE(c)->fp_scratch_reg2;
            } else if (rc == REG_CLASS_XMM) {
                if (BE(c)->core.emit_load_fp) {
                    BE(c)->core.emit_load_fp(c, BE(c)->fp_scratch_reg2, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off));
                }
                phys_src2 = BE(c)->fp_scratch_reg2;
            } else {
                if (BE(c)->core.emit_load) {
                    BE(c)->core.emit_load(c, BE(c)->scratch_reg2 /* r11 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off));
                }
                phys_src2 = BE(c)->scratch_reg2;
            }
        }
        if (spill_dst >= 0 && !d128_sp && !d64_sp) {
            RegClass rc = regalloc_get_class_for_temp(&c->regalloc, instr->temp_dest);
            if (instr->op == OP_RVV_VSSE || instr->op == OP_RVV_VSUXEI || instr->op == OP_V128_SCATTER) {
                int32_t slot_off = spill_base_offset + (spill_dst + 1) * 8;
                /* temp_dest is VEC class here: 16-byte home, see src1 reload. */
                if ((BE(c)->simd128 && BE(c)->simd128->emit_vload)) {
                    BE(c)->simd128->emit_vload(c, BE(c)->fp_scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -(slot_off + 8)));
                }
                phys_dst = BE(c)->fp_scratch_reg1;
            } else if (rc == REG_CLASS_VEC || rc == REG_CLASS_XMM) {
                phys_dst = BE(c)->fp_scratch_reg1;
            } else {
                phys_dst = BE(c)->scratch_reg1;
            }
        }

        MCEmitCtx m = {
            .instrs = instrs,
            .count = count,
            .label_count = label_count,
            .label_defined = label_defined,
            .label_offsets = label_offsets,
            .label_patches = label_patches,
            .label_patch_counts = label_patch_counts,
            .label_patch_caps = label_patch_caps,
            .call_idx = call_idx,
            .instr = instr,
            .phys_dst = phys_dst,
            .phys_src1 = phys_src1,
            .phys_src2 = phys_src2,
            .spill_dst = spill_dst,
            .g128_dhi = g128_dhi,
            .g128_s1hi = g128_s1hi,
            .g128_s2hi = g128_s2hi,
            .g64_dhi = g64_dhi,
            .g64_s1hi = g64_s1hi,
            .g64_s2hi = g64_s2hi,
            .i = i,
            .spill_base_offset = spill_base_offset,
        };
        (void)(zc_lp64_emit_field(c, instr, phys_dst, phys_src1, phys_src2, NULL) || zc_mc_emit_scalar(c, &m) ||
            zc_mc_emit_wide(c, &m) ||
            zc_mc_emit_atomic(c, &m) ||
            zc_mc_emit_fp(c, &m) ||
            zc_mc_emit_sse(c, &m) ||
            zc_mc_emit_avx2(c, &m) ||
            zc_mc_emit_avx512(c, &m) ||
            zc_mc_emit_mask(c, &m) ||
            zc_mc_emit_v128(c, &m) ||
            zc_mc_emit_sve(c, &m) ||
            zc_mc_emit_rvv(c, &m) ||
            zc_mc_emit_control(c, &m));
        call_idx = m.call_idx;
        phys_dst = m.phys_dst;
        phys_src1 = m.phys_src1;
        phys_src2 = m.phys_src2;
        spill_dst = m.spill_dst;
        g128_dhi = m.g128_dhi;
        g128_s1hi = m.g128_s1hi;
        g128_s2hi = m.g128_s2hi;
        g64_dhi = m.g64_dhi;
        g64_s1hi = m.g64_s1hi;
        g64_s2hi = m.g64_s2hi;

        /* C99 width semantics (Sprint 119, slice 2): canonicalize a
         * narrow-int result to its C width before any spill-back so
         * the stored value is the extended one. Mark-first: a C99
         * width mark is a per-op parameter (byte widths 1/2/4 signed
         * or 8+1/2/4 unsigned, plus bitfield bit widths 3..7) and a
         * marked op is never OVF-adjacent - the zero_san trap
         * consumes the mark slot (see below). OP_OVF_TRAP is never
         * extended itself: its width is CHECK metadata, not a value
         * mark.
         *
         * Clean-value deferral: when the preceding ALU op's mark was
         * stolen by this OP_OVF_TRAP, the check must see the raw
         * 64-bit result and the flags the ALU op set. The trap frame
         * therefore emits the ALU result's tag-driven C99 extend
         * AFTER the check (same temp => same physical register). On
         * values that survive the check that deferred extend is a
         * provable no-op: the check traps exactly when the extension
         * would change the value (the 64-bit result of a narrow
         * signed add/sub/mul already carries the sign extension in
         * its upper bits when it fits; width-8 needs no extend). An
         * in-place SEXTn/ZEXTn on the same temp after the trap makes
         * the deferred extend redundant too. */
        {
            const Instr *ext = NULL;
            int ew = 0, esign = 0;
            if (instr->op == OP_OVF_TRAP && i > 0) {
                const Instr *pv = &instrs[i - 1];
                if (pv->op != OP_OVF_TRAP && pv->temp_dest != TEMP_NONE &&
                    pv->temp_dest == instr->temp_dest &&
                    zc_tag_extend(c, pv, &ew, &esign) &&
                    !zc_next_canonicalizes(c,
                                           i + 1 < count ? &instrs[i + 1] : NULL,
                                           instr->temp_dest)) {
                    ext = pv;
                }
            } else if (instr->op != OP_OVF_TRAP && instr->temp_dest != TEMP_NONE &&
                       zc_mark_extend(instr, &ew, &esign)) {
                ext = instr;
            }
            if (ext && BE(c)->core.emit_extend) {
                BE(c)->core.emit_extend(c, phys_dst, phys_dst, ew, esign);
            }
        }

        /* If destination temp was spilled, store the scratch register back
         * to the frame spill slot (FP scratch + movsd for FP-class). A spilled
         * GPR128 dst stores BOTH halves to the two slots (Sprint 109 spill fix).
         * OP_OVF_TRAP is a pure check: the preceding op's own store-back
         * already persisted the value, so re-storing here would overwrite
         * the slot with scratch-register garbage on ISAs where the check
         * is skipped. */
        if (spill_dst >= 0 && instr->op != OP_OVF_TRAP && instr->op != OP_RVV_VSSE && instr->op != OP_RVV_VSUXEI && instr->op != OP_V128_SCATTER) {
            int32_t slot_off = spill_base_offset + (spill_dst + 1) * 8;
            if (d128_sp) {
                if (BE(c)->core.emit_store) {
                    BE(c)->core.emit_store(c, g128_dlo, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off));
                    BE(c)->core.emit_store(c, g128_dhi, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off - 8));
                }
            } else if (d64_sp) {
                /* Sprint 170 (rv32 i64): ONE 8-byte slot - lo at slot*8,
                 * hi at slot*8+4. */
                if (BE(c)->core.emit_store) {
                    BE(c)->core.emit_store(c, g64_dlo, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off));
                    BE(c)->core.emit_store(c, g64_dhi, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off + 4));
                }
            } else if (regalloc_get_class_for_temp(&c->regalloc, instr->temp_dest) == REG_CLASS_VEC) {
                /* 16-byte home covers slots (S, S+1): see src1 reload. */
                if ((BE(c)->simd128 && BE(c)->simd128->emit_vstore)) {
                    BE(c)->simd128->emit_vstore(c, BE(c)->fp_scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -(slot_off + 8)));
                }
            } else if (regalloc_get_class_for_temp(&c->regalloc, instr->temp_dest) == REG_CLASS_XMM) {
                if (BE(c)->core.emit_store_fp) {
                    BE(c)->core.emit_store_fp(c, BE(c)->fp_scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off));
                }
            } else if (BE(c)->core.emit_store) {
                written = zc_adjacent_spill_store(c, instr, spill_dst, -slot_off, NULL);
            }
        }
    }

    c->mc_label_state = NULL;

    for (size_t i = 0; i < label_count; i++) {
        free(label_patches ? label_patches[i] : NULL);
    }
    free(label_defined);
    free(label_offsets);
    free(label_patches);
    free(label_patch_counts);
    free(label_patch_caps);
}


