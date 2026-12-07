/* AST Lowering - IR to Machine Code Emission */

#include "zero_cc/ir/ast_lowering_internal.h"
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
static void x86mc_emit_san_check_branch(ZeroCCCompiler *c, uint8_t jcc,
                                        int phys, int width, int op) {
    me_emit_u8(c, jcc);
    size_t dp = me_get_offset(c);
    me_emit_u8(c, 0x02);  /* displacement placeholder (trap-only size) */
    if (c->sanitize_report) x86mc_emit_san_report_block(c, phys, width, op);
    me_emit_u8(c, 0x0F);
    me_emit_u8(c, 0x0B);  /* ud2 */
    int32_t d = (int32_t)(me_get_offset(c) - (dp + 1));
    if (d < -128 || d > 127) {
        fprintf(stderr, "zerocc: internal: zero_san report block exceeds rel8 range\n");
        abort();
    }
    c->text_section.data[dp] = (uint8_t)(int8_t)d;
}

/* Emit machine code from IR with allocated registers */
void emit_ir_to_machine_code(ZeroCCCompiler *c, int32_t spill_base_offset) {
    const Instr *instrs = ir_get_buffer(c);
    size_t count = ir_get_count(c);
    c->lowering.fn_dirty_upper = ir_buffer_dirties_upper(instrs, count);
    size_t label_count = c->ir_next_label;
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

    for (size_t i = 0; i < count; i++) {
        const Instr *instr = &instrs[i];
        if (instr->op == OP_DEAD || instr->op == OP_NOP ||
            instr->op == OP_CALL_ARG || instr->op == OP_ASM_ARG ||
            instr->op == OP_ASM_LABEL) {
            continue;
        }

        if (c->debug_info && instr->line > 0) {
            zero_cc_dwarf_add_line(c, me_get_offset(c), instr->line, instr->col, true);
        }

        /* Sprint 136, Phase 2: integrated inline assembler for machine code */
        if (instr->op == OP_ASM) {
            if (BE(c)->core.emit_inline_asm_mc) {
                BE(c)->core.emit_inline_asm_mc(c, i);
            }
            continue;
        }

        /* Frame pointer (0xFF) should NOT be allocated - use actual FP register */
        int phys_dst = (instr->temp_dest== TEMP_NONE) ? BE(c)->fp_reg : regalloc_get_reg_for_temp(&c->regalloc, instr->temp_dest);
        int phys_src1 = (instr->temp_src1== TEMP_NONE) ? BE(c)->fp_reg : regalloc_get_reg_for_temp(&c->regalloc, instr->temp_src1);
        int phys_src2 = (instr->temp_src2== TEMP_NONE) ? BE(c)->fp_reg : regalloc_get_reg_for_temp(&c->regalloc, instr->temp_src2);

        /* Check for spilled temps that need reloading / storing.
         * OP_CALL / OP_SYSCALL / OP_CLONE pack arg_count in temp_dest and resolve their
         * argument temps themselves (from the side table). */
        int spill_src1 = (instr->op == OP_CALL || instr->op == OP_SYSCALL || instr->op == OP_CLONE) ? -1 : regalloc_get_spill_slot_for_temp(&c->regalloc, instr->temp_src1);
        int spill_src2 = (instr->op == OP_CALL || instr->op == OP_SYSCALL || instr->op == OP_CLONE) ? -1 : regalloc_get_spill_slot_for_temp(&c->regalloc, instr->temp_src2);
        int spill_dst  = (instr->op == OP_CALL || instr->op == OP_SYSCALL || instr->op == OP_CLONE) ? -1 : regalloc_get_spill_slot_for_temp(&c->regalloc, instr->temp_dest);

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
                      instr->op == OP_LOAD128 || instr->op == OP_STORE128 ||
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
                     (c->isa == ISA_RISCV32 && instr->op == OP_OVF_TRAP && instr->width == 8));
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
            (c->isa == ISA_RISCV32 && instr->op == OP_OVF_TRAP && instr->width == 8 &&
             instr->temp_src1 != TEMP_NONE);
        bool s2_64 = instr->op == OP_ADD64 || instr->op == OP_SUB64 ||
            instr->op == OP_MUL64 || instr->op == OP_AND64 ||
            instr->op == OP_OR64  || instr->op == OP_XOR64 ||
            instr->op == OP_CMP64 ||
            instr->op == OP_DIV64 || instr->op == OP_MOD64 ||
            instr->op == OP_UDIV64 || instr->op == OP_UMOD64 ||
            (c->isa == ISA_RISCV32 && instr->op == OP_OVF_TRAP && instr->width == 8 &&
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
        if (instr->op == OP_OVF_TRAP && instr->width == 8 && c->isa == ISA_RISCV32 && spill_dst >= 0) {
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

        /* Reload spilled sources into scratch registers (64-bit / FP). FP-class values
         * use the FP scratch XMMs with movsd (emit_load_fp); GPR values use
         * r10/r11 (C8). GPR128 operands are handled above (skipped here). */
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
                if (BE(c)->core.emit_load) {
                    BE(c)->core.emit_load(c, BE(c)->scratch_reg1 /* r10 */, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off));
                }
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

        switch (instr->op) {
            /* Parameter saving */
            case OP_PARAM_SAVE_INT:
                if (BE(c)->core.emit_param_save_int) {
                    BE(c)->core.emit_param_save_int(c, (int)instr->imm, (int32_t)instr->imm64);
                }
                break;

            case OP_PARAM_SAVE_FP:
                if (BE(c)->core.emit_param_save_fp) {
                    BE(c)->core.emit_param_save_fp(c, (int)instr->imm, (int32_t)instr->imm64, (int)instr->cond);
                }
                break;

            case OP_PARAM_LOAD: {
                bool is_fp = instr->cond != 0;
                int arg_idx = (int)instr->imm;
                if (is_fp) {
                    if (arg_idx >= 0 && arg_idx < BE(c)->conv->fp_arg_reg_count) {
                        int src_reg = BE(c)->conv->fp_arg_regs[arg_idx];
                        if (phys_dst != src_reg && BE(c)->core.emit_fp_mov) {
                            BE(c)->core.emit_fp_mov(c, phys_dst, src_reg);
                        }
                    }
                } else {
                    if (arg_idx >= 0 && arg_idx < BE(c)->conv->int_arg_reg_count) {
                        int src_reg = BE(c)->conv->int_arg_regs[arg_idx];
                        if (phys_dst != src_reg && BE(c)->core.emit_mov_reg) {
                            BE(c)->core.emit_mov_reg(c, phys_dst, src_reg);
                        }
                    }
                }
                break;
            }

            case OP_VARIADIC_SPILL:
                if (BE(c)->core.emit_variadic_spill) {
                    BE(c)->core.emit_variadic_spill(c, (int)instr->imm, (int32_t)instr->imm64);
                }
                break;

            case OP_MOV_IMM:
                BE(c)->core.emit_mov_imm(c, phys_dst, instr->imm64);
                break;

            case OP_MOV_MEM:
                BE(c)->core.emit_store(c, phys_src1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, (int32_t)instr->imm64));
                break;

            case OP_MOV:
                BE(c)->core.emit_load(c, phys_dst, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, (int32_t)instr->imm64));
                break;

            case OP_MOV_REG:
                if (phys_dst != phys_src1) {
                    BE(c)->core.emit_mov_reg(c, phys_dst, phys_src1);
                }
                break;

            case OP_LEA:
                BE(c)->core.emit_lea(c, phys_dst, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, (int32_t)instr->imm64));
                break;

            case OP_ADD:
                BE(c)->core.emit_add(c, phys_dst, phys_src1, phys_src2);
                break;

            case OP_SUB:
                BE(c)->core.emit_sub(c, phys_dst, phys_src1, phys_src2);
                break;

            /* zero_san v1 (x86-64): signed-integer-overflow trap after signed
             * add/sub/mul. The preceding op set the CPU flags; we check whether
             * the raw 64-bit result fits in `width` signed bits and trap (ud2)
             * if not. All inline, no labels/fixups needed. */
            case OP_OVF_TRAP: {
                if (c->isa != ISA_X86_64) {
                    /* Sprint 163: compare-based check on aarch64/riscv.
                     * The operands (a, b) + op are carried in temp_src1/
                     * temp_src2 + imm; the shared loop has already resolved
                     * them to phys_src1/phys_src2 (with spill reloads), so
                     * they are valid here. */
                    int width = zc_ovf_trap_width(c, instr);
                    int op = (int)instr->imm;
                    if (c->isa == ISA_RISCV32 && width == 8) {
                        if ((BE(c)->int128 && BE(c)->int128->emit_ovf_trap64)) {
                            BE(c)->int128->emit_ovf_trap64(c, phys_dst, g64_dhi,
                                                  phys_src1, g64_s1hi,
                                                  phys_src2, g64_s2hi,
                                                  width, op);
                        }
                    } else if (BE(c)->core.emit_ovf_trap) {
                        BE(c)->core.emit_ovf_trap(c, phys_dst, phys_src1, phys_src2, width, op);
                    }
                    break;
                }
                int width = zc_ovf_trap_width(c, instr);
                bool is_spilled = (spill_dst >= 0);
                int phys = phys_dst;          /* register holding the result */
                int scratch = is_spilled ? BE(c)->scratch_reg2 : BE(c)->scratch_reg1;

                /* Follow-on (Sprint 166): div-by-zero / shift-count checks.
                 * These test a register directly (no OF flag). phys_dst holds
                 * the divisor/count temp (set at lowering). */
                int op = (int)instr->imm;
                if (op == ZC_OVF_OP_DIV_ZERO || op == ZC_OVF_OP_REM_ZERO ||
                    op == ZC_OVF_OP_SHIFT_COUNT || op == ZC_OVF_OP_NULL_PTR ||
                    op == ZC_OVF_OP_VLA_BOUND || op == ZC_OVF_OP_BOOL_ENUM ||
                    op == ZC_OVF_OP_PTR_OVERFLOW) {
                    uint8_t rex = 0x48 | ((phys >= 8) ? 0x04 : 0) | ((phys >= 8) ? 0x01 : 0);
                    if (op == ZC_OVF_OP_DIV_ZERO || op == ZC_OVF_OP_REM_ZERO ||
                        op == ZC_OVF_OP_NULL_PTR || op == ZC_OVF_OP_PTR_OVERFLOW) {
                        /* test %phys,%phys  (REX + 0x85 /r, mod=11, reg=phys, r/m=phys) */
                        me_emit_u8(c, rex);
                        me_emit_u8(c, 0x85);
                        me_emit_u8(c, 0xC0 | ((phys & 7) << 3) | (phys & 7));
                        /* jnz: skip the trap when ptr/divisor != 0 */
                        x86mc_emit_san_check_branch(c, 0x75, phys, width, op);
                        break;
                    } else if (op == ZC_OVF_OP_VLA_BOUND) {
                        /* cmp $0,%phys; jg skip (0x7F) */
                        uint8_t rex_cmp = 0x48 | ((phys >= 8) ? 0x01 : 0);
                        me_emit_u8(c, rex_cmp);
                        me_emit_u8(c, 0x83);
                        me_emit_u8(c, 0xC0 | (7 << 3) | (phys & 7));
                        me_emit_u8(c, 0x00);
                        x86mc_emit_san_check_branch(c, 0x7F, phys, width, op);
                        break;
                    } else if (op == ZC_OVF_OP_BOOL_ENUM) {
                        /* cmp $1,%phys; jbe skip (0x76) */
                        uint8_t rex_cmp = 0x48 | ((phys >= 8) ? 0x01 : 0);
                        me_emit_u8(c, rex_cmp);
                        me_emit_u8(c, 0x83);
                        me_emit_u8(c, 0xC0 | (7 << 3) | (phys & 7));
                        me_emit_u8(c, 0x01);
                        x86mc_emit_san_check_branch(c, 0x76, phys, width, op);
                        break;
                    } else { /* ZC_OVF_OP_SHIFT_COUNT */
                        /* Two skip-triplets (count bound = operand bits, width*8):
                         * cmp $0,%phys; jge <trap>     (count < 0 -> trap)
                         * cmp $W,%phys; jl  <trap>     (count >= W -> trap)
                         * (0x83 = imm8 form - 0x81 would consume 4 immediate bytes) */
                        me_emit_u8(c, rex);
                        me_emit_u8(c, 0x83);
                        me_emit_u8(c, 0xC0 | (7 << 3) | (phys & 7));
                        me_emit_u8(c, 0x00);
                        x86mc_emit_san_check_branch(c, 0x7D, phys, width, op);  /* jge: count >= 0 */
                        me_emit_u8(c, rex);
                        me_emit_u8(c, 0x83);
                        me_emit_u8(c, 0xC0 | (7 << 3) | (phys & 7));
                        me_emit_u8(c, (uint8_t)(width * 8));
                        x86mc_emit_san_check_branch(c, 0x7C, phys, width, op);  /* jl: count < bits */
                        break;
                    }
                }

                /* REX prefix: 0100WRAB.
                 * W=1 (64-bit). R (bit 2, val 0x04) extends the reg field.
                 * B (bit 0, val 0x01) extends the r/m field. */
                uint8_t rex_mov  = 0x48 | ((phys  >= 8) ? 0x04 : 0) | ((scratch >= 8) ? 0x01 : 0);
                uint8_t rex_alu  = 0x48 | ((scratch >= 8) ? 0x01 : 0);   /* reg field hardcoded (4=SHL,7=SAR) */
                uint8_t rex_cmp  = 0x48 | ((scratch >= 8) ? 0x04 : 0) | ((phys  >= 8) ? 0x01 : 0);

                if (width >= 8) {
                    /* 64-bit: jno skips the trap when no overflow (OF=0).
                     * Overflow (OF=1) falls through to the report block
                     * (when -fsanitize-trap) + ud2. */
                    x86mc_emit_san_check_branch(c, 0x71, phys, width, op);
                } else {
                    /* Narrow: sign-extension round-trip check.
                     * scratch = (phys << (64-N)) >> (64-N) [arithmetic].
                     * If scratch == phys, value fits in N bits -> skip trap.
                     * Otherwise -> overflow -> trap. */
                    int shift = 64 - width * 8;
                    /* movq %phys, %scratch  (REX + 0x89 /r, mod=11, reg=phys, r/m=scratch) */
                    me_emit_u8(c, rex_mov);
                    me_emit_u8(c, 0x89);
                    me_emit_u8(c, 0xC0 | ((phys & 7) << 3) | (scratch & 7));

                    /* shq $shift, %scratch  (REX + C1 /4 ib, mod=11, reg=4=SHL, r/m=scratch) */
                    me_emit_u8(c, rex_alu);
                    me_emit_u8(c, 0xC1);
                    me_emit_u8(c, 0xC0 | (4 << 3) | (scratch & 7));
                    me_emit_u8(c, (uint8_t)shift);

                    /* sarq $shift, %scratch  (REX + C1 /7 ib, mod=11, reg=7=SAR, r/m=scratch) */
                    me_emit_u8(c, rex_alu);
                    me_emit_u8(c, 0xC1);
                    me_emit_u8(c, 0xC0 | (7 << 3) | (scratch & 7));
                    me_emit_u8(c, (uint8_t)shift);

                    /* cmp %scratch, %phys  (REX + 0x39 /r, mod=11, reg=scratch, r/m=phys;
                     * computes phys - scratch) */
                    me_emit_u8(c, rex_cmp);
                    me_emit_u8(c, 0x39);
                    me_emit_u8(c, 0xC0 | ((scratch & 7) << 3) | (phys & 7));

                    /* je: if equal (fits), skip the report block + ud2 */
                    x86mc_emit_san_check_branch(c, 0x74, phys, width, op);
                }
                break;
            }

            case OP_ASAN_CHECK: {
                int phys = phys_src1;
                int size = (int)instr->imm;
                int is_write = (int)instr->imm64;
                if (c->isa == ISA_X86_64) {
                    uint8_t rex_mov = 0x49 | ((phys >= 8) ? 0x04 : 0);
                    /* mov %phys, %r11 */
                    me_emit_u8(c, rex_mov);
                    me_emit_u8(c, 0x89);
                    me_emit_u8(c, 0xC0 | ((phys & 7) << 3) | 3);
                    /* shrq $3, %r11 */
                    me_emit_u8(c, 0x49); me_emit_u8(c, 0xC1); me_emit_u8(c, 0xEB); me_emit_u8(c, 0x03);
                    /* movabsq $&__asan_shadow_offset, %r10 */
                    me_emit_u8(c, 0x49); me_emit_u8(c, 0xBA);
                    if (c->jit_mode) {
                        extern uintptr_t __asan_shadow_offset;
                        uintptr_t s_off_addr = (uintptr_t)&__asan_shadow_offset;
                        zero_cc_emit_u64(&c->text_section, s_off_addr);
                    } else {
                        zero_cc_emit_u64(&c->text_section, 0);
                        if (c->reloc_count < ZERO_CC_MAX_RELOCS) {
                            ZeroCCReloc *r = &c->relocs[c->reloc_count++];
                            r->text_patch_offset = c->text_section.length - 8;
                            snprintf(r->target_symbol, sizeof(r->target_symbol), "__asan_shadow_offset");
                            r->is_call = false;
                            r->is_abs_call = false;
                            r->is_tls = false;
                        }
                    }
                    /* movq (%r10), %r10 */
                    me_emit_u8(c, 0x4D); me_emit_u8(c, 0x8B); me_emit_u8(c, 0x12);
                    /* movzbq (%r10, %r11), %r10 */
                    me_emit_u8(c, 0x4F); me_emit_u8(c, 0x0F); me_emit_u8(c, 0xB6); me_emit_u8(c, 0x14); me_emit_u8(c, 0x1A);
                    /* testq %r10, %r10 */
                    me_emit_u8(c, 0x4D); me_emit_u8(c, 0x85); me_emit_u8(c, 0xD2);
                    /* jz .ok */
                    size_t jz_patch = c->text_section.length;
                    me_emit_u8(c, 0x74); me_emit_u8(c, 0x00);
                    /* cmpq $7, %r10 */
                    me_emit_u8(c, 0x49); me_emit_u8(c, 0x83); me_emit_u8(c, 0xFA); me_emit_u8(c, 0x07);
                    /* ja .fail */
                    size_t ja_patch = c->text_section.length;
                    me_emit_u8(c, 0x77); me_emit_u8(c, 0x00);
                    /* mov %phys, %r11 */
                    me_emit_u8(c, rex_mov); me_emit_u8(c, 0x89); me_emit_u8(c, 0xC0 | ((phys & 7) << 3) | 3);
                    /* andq $7, %r11 */
                    me_emit_u8(c, 0x49); me_emit_u8(c, 0x83); me_emit_u8(c, 0xE3); me_emit_u8(c, 0x07);
                    /* addq $size, %r11 */
                    me_emit_u8(c, 0x49); me_emit_u8(c, 0x83); me_emit_u8(c, 0xC3); me_emit_u8(c, (uint8_t)size);
                    /* cmpq %r10, %r11 */
                    me_emit_u8(c, 0x4D); me_emit_u8(c, 0x39); me_emit_u8(c, 0xD3);
                    /* jbe .ok */
                    size_t jbe_patch = c->text_section.length;
                    me_emit_u8(c, 0x76); me_emit_u8(c, 0x00);

                    /* .fail: call __asan_report_error(addr, size, is_write, poison) */
                    size_t fail_loc = c->text_section.length;
                    c->text_section.data[ja_patch + 1] = (uint8_t)(fail_loc - (ja_patch + 2));
                    /* mov %phys, %rdi */
                    uint8_t rex_rdi = 0x48 | ((phys >= 8) ? 0x04 : 0);
                    me_emit_u8(c, rex_rdi); me_emit_u8(c, 0x89); me_emit_u8(c, 0xC0 | ((phys & 7) << 3) | 7);
                    /* mov $size, %esi */
                    me_emit_u8(c, 0xBE); me_emit_u32(c, (uint32_t)size);
                    /* mov $is_write, %edx */
                    me_emit_u8(c, 0xBA); me_emit_u32(c, (uint32_t)is_write);
                    /* mov %r10, %rcx */
                    me_emit_u8(c, 0x4C); me_emit_u8(c, 0x89); me_emit_u8(c, 0xD1);
                    BE(c)->core.emit_call(c, "__asan_report_error");
                    me_emit_u8(c, 0x0F); me_emit_u8(c, 0x0B); /* ud2 */

                    /* .ok: */
                    size_t ok_loc = c->text_section.length;
                    c->text_section.data[jz_patch + 1] = (uint8_t)(ok_loc - (jz_patch + 2));
                    c->text_section.data[jbe_patch + 1] = (uint8_t)(ok_loc - (jbe_patch + 2));
                } else if (BE(c)->core.emit_asan_check) {
                    BE(c)->core.emit_asan_check(c, phys, size, is_write);
                }
                break;
            }

            case OP_NEG:
                if (BE(c)->core.emit_neg) {
                    BE(c)->core.emit_neg(c, phys_dst, phys_src1);
                }
                break;

            case OP_SEXT8: case OP_SEXT16: case OP_SEXT32:
            case OP_ZEXT8: case OP_ZEXT16: case OP_ZEXT32:
                if (BE(c)->core.emit_extend) {
                    int ext_width = (instr->op == OP_SEXT16 || instr->op == OP_ZEXT16) ? 2
                                     : (instr->op == OP_SEXT32 || instr->op == OP_ZEXT32) ? 4 : 1;
                    int ext_sign  = (instr->op >= OP_SEXT8 && instr->op <= OP_SEXT32) ? 1 : 0;
                    BE(c)->core.emit_extend(c, phys_dst, phys_src1, ext_width, ext_sign);
                }
                break;

            case OP_MUL:
                BE(c)->core.emit_mul(c, phys_dst, phys_src1, phys_src2);
                break;

            case OP_DIV:
                c->lowering.div_is_unsigned = zc_div_is_unsigned(c, instr);
                BE(c)->core.emit_div(c, phys_dst, phys_src1, phys_src2);
                c->lowering.div_is_unsigned = 0;
                break;

            case OP_MOD:
                c->lowering.div_is_unsigned = zc_div_is_unsigned(c, instr);
                BE(c)->core.emit_mod(c, phys_dst, phys_src1, phys_src2);
                c->lowering.div_is_unsigned = 0;
                break;

            case OP_AND:
                BE(c)->core.emit_and(c, phys_dst, phys_src1, phys_src2);
                break;

            case OP_OR:
                BE(c)->core.emit_or(c, phys_dst, phys_src1, phys_src2);
                break;

            case OP_XOR:
                BE(c)->core.emit_xor(c, phys_dst, phys_src1, phys_src2);
                break;

            /* GNU __int128 (Sprint 109): 128-bit ops on a (lo,hi) GPR128 pair.
             * phys_dst/phys_src1/phys_src2 are the low halves and g128_dhi/g128_s1hi/
             * g128_s2hi are the high halves, both spill-aware (a spilled GPR128 temp
             * is reloaded into a reserved scratch pair; see the block above). */
            case OP_ADD128:
                if ((BE(c)->int128 && BE(c)->int128->emit_add128))
                    BE(c)->int128->emit_add128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi,
                        phys_src2, g128_s2hi);
                break;
            case OP_SUB128:
                if ((BE(c)->int128 && BE(c)->int128->emit_sub128))
                    BE(c)->int128->emit_sub128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi,
                        phys_src2, g128_s2hi);
                break;
            case OP_MUL128:
                if ((BE(c)->int128 && BE(c)->int128->emit_mul128))
                    BE(c)->int128->emit_mul128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi,
                        phys_src2, g128_s2hi);
                break;
            case OP_AND128:
                if ((BE(c)->int128 && BE(c)->int128->emit_and128))
                    BE(c)->int128->emit_and128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi,
                        phys_src2, g128_s2hi);
                break;
            case OP_OR128:
                if ((BE(c)->int128 && BE(c)->int128->emit_or128))
                    BE(c)->int128->emit_or128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi,
                        phys_src2, g128_s2hi);
                break;
            case OP_XOR128:
                if ((BE(c)->int128 && BE(c)->int128->emit_xor128))
                    BE(c)->int128->emit_xor128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi,
                        phys_src2, g128_s2hi);
                break;
            case OP_NOT128:
                if ((BE(c)->int128 && BE(c)->int128->emit_not128))
                    BE(c)->int128->emit_not128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi);
                break;
            case OP_NEG128:
                if ((BE(c)->int128 && BE(c)->int128->emit_neg128))
                    BE(c)->int128->emit_neg128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi);
                break;
            case OP_MOV128:
                if ((BE(c)->simd128 && BE(c)->simd128->emit_mov128))
                    BE(c)->simd128->emit_mov128(c, phys_dst, g128_dhi,
                        phys_src1, g128_s1hi);
                break;
            case OP_MOV128_IMM:
                if ((BE(c)->simd128 && BE(c)->simd128->emit_mov128_imm))
                    BE(c)->simd128->emit_mov128_imm(c, phys_dst, g128_dhi,
                        instr->imm64);
                break;
            case OP_LOAD128:
                if ((BE(c)->int128 && BE(c)->int128->emit_load128))
                    BE(c)->int128->emit_load128(c, phys_dst, g128_dhi,
                        phys_src1, 0);
                break;
            case OP_STORE128:
                if ((BE(c)->int128 && BE(c)->int128->emit_store128))
                    BE(c)->int128->emit_store128(c, phys_src1,
                        g128_s1hi,
                        phys_src2, 0);
                break;
            case OP_ZEXT64_128:
                if ((BE(c)->int128 && BE(c)->int128->emit_zext64_128))
                    BE(c)->int128->emit_zext64_128(c, phys_dst, g128_dhi,
                        phys_src1);
                break;
            case OP_SEXT64_128:
                if ((BE(c)->int128 && BE(c)->int128->emit_sext64_128))
                    BE(c)->int128->emit_sext64_128(c, phys_dst, g128_dhi,
                        phys_src1);
                break;
            case OP_TRUNC128_64:
                if ((BE(c)->int128 && BE(c)->int128->emit_trunc128_64))
                    BE(c)->int128->emit_trunc128_64(c, phys_dst, phys_src1);
                break;
            case OP_LO128:
                BE(c)->core.emit_mov_reg(c, phys_dst, phys_src1);  /* dest = src1.lo (phys_src1 is spill-aware) */
                break;
            case OP_HI128:
                BE(c)->core.emit_mov_reg(c, phys_dst, g128_s1hi);
                break;
            case OP_MK128:
                BE(c)->core.emit_mov_reg(c, phys_dst, phys_src1);  /* dest.lo = src1 */
                BE(c)->core.emit_mov_reg(c, g128_dhi, phys_src2);  /* dest.hi = src2 */
                break;

            /* --- Sprint 170 (rv32 i64): 64-bit (lo,hi) pair ops --- */
            case OP_ADD64:
                if ((BE(c)->int128 && BE(c)->int128->emit_add64))
                    BE(c)->int128->emit_add64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_SUB64:
                if ((BE(c)->int128 && BE(c)->int128->emit_sub64))
                    BE(c)->int128->emit_sub64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_MUL64:
                if ((BE(c)->int128 && BE(c)->int128->emit_mul64))
                    BE(c)->int128->emit_mul64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_AND64:
                if ((BE(c)->int128 && BE(c)->int128->emit_and64))
                    BE(c)->int128->emit_and64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_OR64:
                if ((BE(c)->int128 && BE(c)->int128->emit_or64))
                    BE(c)->int128->emit_or64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_XOR64:
                if ((BE(c)->int128 && BE(c)->int128->emit_xor64))
                    BE(c)->int128->emit_xor64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_NOT64:
                if ((BE(c)->int128 && BE(c)->int128->emit_not64))
                    BE(c)->int128->emit_not64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi);
                break;
            case OP_NEG64:
                if ((BE(c)->int128 && BE(c)->int128->emit_neg64))
                    BE(c)->int128->emit_neg64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi);
                break;
            case OP_SHL64:
                if ((BE(c)->int128 && BE(c)->int128->emit_shl64))
                    BE(c)->int128->emit_shl64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2);
                break;
            case OP_SHR64:
                if ((BE(c)->int128 && BE(c)->int128->emit_shr64))
                    BE(c)->int128->emit_shr64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2);
                break;
            case OP_SAR64:
                if ((BE(c)->int128 && BE(c)->int128->emit_sar64))
                    BE(c)->int128->emit_sar64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2);
                break;
            case OP_CMP64:
                /* RISC-V: record the operand pairs for flag re-materialization
                 * by the following OP_COND_SET / branch. */
                if ((BE(c)->int128 && BE(c)->int128->emit_cmp64))
                    BE(c)->int128->emit_cmp64(c, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_MOV64:
                if ((BE(c)->int128 && BE(c)->int128->emit_mov64))
                    BE(c)->int128->emit_mov64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi);
                break;
            case OP_LOAD64:
                if ((BE(c)->int128 && BE(c)->int128->emit_load64))
                    BE(c)->int128->emit_load64(c, phys_dst, g64_dhi, phys_src1, (int32_t)instr->imm);
                break;
            case OP_STORE64:
                if ((BE(c)->int128 && BE(c)->int128->emit_store64))
                    BE(c)->int128->emit_store64(c, phys_src1, g64_s1hi, phys_src2, (int32_t)instr->imm);
                break;
            case OP_ZEXT32_64:
                if ((BE(c)->int128 && BE(c)->int128->emit_zext32_64))
                    BE(c)->int128->emit_zext32_64(c, phys_dst, g64_dhi, phys_src1);
                break;
            case OP_SEXT32_64:
                if ((BE(c)->int128 && BE(c)->int128->emit_sext32_64))
                    BE(c)->int128->emit_sext32_64(c, phys_dst, g64_dhi, phys_src1);
                break;
            case OP_TRUNC64_32:
                if ((BE(c)->int128 && BE(c)->int128->emit_trunc64_32))
                    BE(c)->int128->emit_trunc64_32(c, phys_dst, phys_src1, g64_s1hi);
                break;
            case OP_HI64:
                BE(c)->core.emit_mov_reg(c, phys_dst, g64_s1hi);
                break;
            case OP_MK64:
                BE(c)->core.emit_mov_reg(c, phys_dst, phys_src1);
                BE(c)->core.emit_mov_reg(c, g64_dhi, phys_src2);
                break;
            case OP_MOV64_IMM:
                if ((BE(c)->int128 && BE(c)->int128->emit_mov64_imm))
                    BE(c)->int128->emit_mov64_imm(c, phys_dst, g64_dhi, instr->imm64);
                break;
            case OP_DIV64:
                if ((BE(c)->int128 && BE(c)->int128->emit_div64))
                    BE(c)->int128->emit_div64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_MOD64:
                if ((BE(c)->int128 && BE(c)->int128->emit_mod64))
                    BE(c)->int128->emit_mod64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_UDIV64:
                if ((BE(c)->int128 && BE(c)->int128->emit_udiv64))
                    BE(c)->int128->emit_udiv64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;
            case OP_UMOD64:
                if ((BE(c)->int128 && BE(c)->int128->emit_umod64))
                    BE(c)->int128->emit_umod64(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi);
                break;

            case OP_SHL:
                BE(c)->core.emit_shl(c, phys_dst, phys_src1, phys_src2);
                break;

            case OP_SHR:
                BE(c)->core.emit_shr(c, phys_dst, phys_src1, phys_src2);
                break;

            case OP_CMP: {
                /* Store operands for RISC-V backend (flags materialization) */
                c->lowering.cmp_src1 = phys_src1;
                c->lowering.cmp_src2 = phys_src2;
                RegClass rc1 = regalloc_get_class_for_temp(&c->regalloc, instr->temp_src1);
                RegClass rc2 = regalloc_get_class_for_temp(&c->regalloc, instr->temp_src2);
                int cmp_fp = (rc1 == REG_CLASS_XMM || rc1 == REG_CLASS_VEC ||
                              rc2 == REG_CLASS_XMM || rc2 == REG_CLASS_VEC);
                c->lowering.cmp_is_fp = cmp_fp;
                if (cmp_fp && BE(c)->core.emit_fp_cmp) {
                    BE(c)->core.emit_fp_cmp(c, phys_src1, phys_src2);
                } else {
                    BE(c)->core.emit_cmp(c, phys_src1, phys_src2);
                }
                break;
            }

            case OP_COND_SET:
                /* set dst based on flags and condition code */
                if (BE(c)->core.emit_cond_set) {
                    BE(c)->core.emit_cond_set(c, phys_dst, (int)instr->cond);
                }
                break;

            case OP_DEREF:
                BE(c)->core.emit_deref(c, phys_dst, phys_src1);
                break;

            case OP_LOAD_BYTE:
                BE(c)->core.emit_load_byte(c, phys_dst, phys_src1);
                break;

            case OP_CMP_ZERO:
                /* RISC-V flags materialization: cmp-zero records the value
                 * against the zero register so a later OP_COND_SET can
                 * re-materialize the predicate (see live-range extension in
                 * live_range_compute for RISC-V). */
                {
                    RegClass rc0 = regalloc_get_class_for_temp(&c->regalloc, instr->temp_src1);
                    c->lowering.cmp_src1 = phys_src1;
                    c->lowering.cmp_src2 = 0;  /* zero register */
                    c->lowering.cmp_is_fp = (rc0 == REG_CLASS_XMM || rc0 == REG_CLASS_VEC);
                    c->lowering.cmp_is_64 = 0;  /* a 32-bit zero test (Sprint 170) */
                }
                BE(c)->core.emit_cmp_zero(c, phys_src1);
                break;

            case OP_CVTTSD2SI:
                if (instr->imm == 1) {   /* double -> _Float16 bits */
                    if (c->emit_asm && BE(c)->core.emit_fp_cvtd2h_asm) BE(c)->core.emit_fp_cvtd2h_asm(c, phys_dst, phys_src1, c->asm_out);
                    else if (!c->emit_asm && BE(c)->core.emit_fp_cvtd2h) BE(c)->core.emit_fp_cvtd2h(c, phys_dst, phys_src1);
                    else { c->had_error = true; snprintf(c->error_msg, sizeof(c->error_msg), "_Float16 is not supported on this target"); }
                    break;
                }
                if (BE(c)->core.emit_fp_cvtsi) {
                    BE(c)->core.emit_fp_cvtsi(c, phys_dst, phys_src1);  /* convert xmm<src> to GPR dst */
                }
                break;

            case OP_CVTSI2SD:
                if (instr->imm == 1) {   /* _Float16 bits -> double */
                    if (c->emit_asm && BE(c)->core.emit_fp_cvth2d_asm) BE(c)->core.emit_fp_cvth2d_asm(c, phys_dst, phys_src1, c->asm_out);
                    else if (!c->emit_asm && BE(c)->core.emit_fp_cvth2d) BE(c)->core.emit_fp_cvth2d(c, phys_dst, phys_src1);
                    else { c->had_error = true; snprintf(c->error_msg, sizeof(c->error_msg), "_Float16 is not supported on this target"); }
                    break;
                }
                if (BE(c)->core.emit_fp_cvtsf) {
                    BE(c)->core.emit_fp_cvtsf(c, phys_dst, phys_src1);  /* convert GPR src to xmm<dst> */
                }
                break;

            case OP_LOAD_16:
                if (BE(c)->core.emit_load_16) {
                    BE(c)->core.emit_load_16(c, phys_dst, phys_src1);
                }
                break;

            case OP_LOAD_32:
                if (BE(c)->core.emit_load_32) {
                    BE(c)->core.emit_load_32(c, phys_dst, phys_src1);
                }
                break;

            case OP_STORE_BYTE:
                if (BE(c)->core.emit_store_byte) {
                    BE(c)->core.emit_store_byte(c, phys_src1, phys_src2);
                }
                break;

            case OP_STORE_16:
                if (BE(c)->core.emit_store_16) {
                    BE(c)->core.emit_store_16(c, phys_src1, phys_src2);
                }
                break;

            case OP_STORE_32:
                if (BE(c)->core.emit_store_32) {
                    BE(c)->core.emit_store_32(c, phys_src1, phys_src2);
                }
                break;

            case OP_STORE_64:
                if (BE(c)->core.emit_store_64) {
                    BE(c)->core.emit_store_64(c, phys_src1, phys_src2);
                }
                break;

            case OP_VLA_ALLOC:
                c->lowering.vla.cur_sp_slot_disp = instr->imm;
                if (BE(c)->core.emit_vla_alloc) {
                    BE(c)->core.emit_vla_alloc(c, phys_dst, phys_src1);
                }
                break;

            case OP_CALLEE_SAVE_STORES:
                /* Handled in emit_prologue_mc at function entry */
                break;

            case OP_CALLEE_SAVE_LOADS:
                /* Emit callee-saved register loads using mask from IR instruction */
                /* Generic implementation using backend's callee_saved_gpr array and slot offsets */
                if (BE(c)->conv && BE(c)->conv->callee_saved_gpr && BE(c)->core.emit_load) {
                    uint32_t mask = (uint32_t)instr->imm64;
                    const int *callee_regs = BE(c)->conv->callee_saved_gpr;
                    const int32_t *slot_offsets = BE(c)->conv->callee_save_slot_offsets;
                    int count = BE(c)->conv->callee_saved_gpr_count;
                    for (int i = 0; i < count; i++) {
                        int reg = callee_regs[i];
                        if ((mask >> reg) & 1u) {
                            /* slot_offsets is indexed by array position (i), not physical reg number */
                            int32_t slot = slot_offsets ? slot_offsets[i] : (8 + (i * 8));
                            BE(c)->core.emit_load(c, reg, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot));
                        }
                    }
                }
                break;

            case OP_ATOMIC_XADD:
                if (BE(c)->core.emit_atomic_xadd) {
                    BE(c)->core.emit_atomic_xadd(c, phys_dst, phys_src1, phys_src2, instr->imm ? instr->imm : 4);
                }
                break;

            case OP_ATOMIC_CMPXCHG: {
                uint32_t exp_t = (uint32_t)instr->imm64;
                int phys_expected = (exp_t == TEMP_NONE) ? BE(c)->fp_reg : regalloc_get_reg_for_temp(&c->regalloc, (int)exp_t);
                if (BE(c)->core.emit_atomic_cmpxchg) {
                    BE(c)->core.emit_atomic_cmpxchg(c, phys_dst, phys_src1, phys_expected, phys_src2, instr->imm ? instr->imm : 4);
                }
                break;
            }

            case OP_ATOMIC_CMPXCHG_BOOL: {
                uint32_t exp_t = (uint32_t)instr->imm64;
                int phys_expected = (exp_t == TEMP_NONE) ? BE(c)->fp_reg : regalloc_get_reg_for_temp(&c->regalloc, (int)exp_t);
                if (BE(c)->core.emit_atomic_cmpxchg_bool) {
                    BE(c)->core.emit_atomic_cmpxchg_bool(c, phys_dst, phys_src1, phys_expected, phys_src2, instr->imm ? instr->imm : 4);
                }
                break;
            }

            case OP_ATOMIC_XCHG:
                if (BE(c)->core.emit_atomic_xchg) {
                    BE(c)->core.emit_atomic_xchg(c, phys_dst, phys_src1, phys_src2, instr->imm ? instr->imm : 4);
                }
                break;

            case OP_ATOMIC_OR:
                if (BE(c)->core.emit_atomic_or) {
                    BE(c)->core.emit_atomic_or(c, phys_dst, phys_src1, phys_src2, instr->imm ? instr->imm : 4);
                }
                break;

            case OP_ATOMIC_AND:
                if (BE(c)->core.emit_atomic_and) {
                    BE(c)->core.emit_atomic_and(c, phys_dst, phys_src1, phys_src2, instr->imm ? instr->imm : 4);
                }
                break;

            case OP_ATOMIC_XOR:
                if (BE(c)->core.emit_atomic_xor) {
                    BE(c)->core.emit_atomic_xor(c, phys_dst, phys_src1, phys_src2, instr->imm ? instr->imm : 4);
                }
                break;

            case OP_MFENCE:
                if (BE(c)->core.emit_mfence) {
                    BE(c)->core.emit_mfence(c);
                }
                break;
            case OP_TRAP:
                if (BE(c)->core.emit_trap) {
                    BE(c)->core.emit_trap(c);
                }
                break;
            case OP_SEMIHOSTING:
                if (BE(c)->core.emit_semihosting) {
                    BE(c)->core.emit_semihosting(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_SYSCALL: {
                /* OS syscall intrinsic. Arguments are packed like OP_CALL:
                 * temp_dest = arg_count, first two in temp_src1/src2, the
                 * rest in OP_CALL_ARG pseudo-instructions. */
                if (!BE(c)->core.emit_syscall) {
                    c->had_error = true;
                    snprintf(c->error_msg, sizeof(c->error_msg),
                             "__zerocc_syscall is not supported on this target");
                    break;
                }
                int s_arg_count = (int)instr->temp_dest;
                int s_arg_temps[8] = {0};
                int s_n = 0;
                if (s_n < s_arg_count && s_n < 2 && instr->temp_src1 != TEMP_NONE) {
                    s_arg_temps[s_n++] = (int)instr->temp_src1;
                }
                if (s_n < s_arg_count && s_n < 2 && instr->temp_src2 != TEMP_NONE) {
                    s_arg_temps[s_n++] = (int)instr->temp_src2;
                }
                for (int a = 2; a < s_arg_count && s_n < 7; a++) {
                    size_t ca_idx = i + 1 + (a - 2);
                    if (ca_idx >= ir_get_count(c)) break;
                    const Instr *ca_instr = ir_get(c, ca_idx);
                    if (ca_instr->op != OP_CALL_ARG) break;
                    if (ca_instr->cond != 0) continue; /* syscall args are integer */
                    s_arg_temps[s_n++] = (int)ca_instr->temp_src1;
                }
                BE(c)->core.emit_syscall(c, s_n, s_arg_temps);
                break;
            }

            case OP_CLONE: {
                if (!BE(c)->core.emit_clone) {
                    c->had_error = true;
                    snprintf(c->error_msg, sizeof(c->error_msg),
                             "__zerocc_clone is not supported on this target");
                    break;
                }
                int s_arg_count = (int)instr->temp_dest;
                int s_arg_temps[8] = {0};
                int s_n = 0;
                if (s_n < s_arg_count && s_n < 2 && instr->temp_src1 != TEMP_NONE) {
                    s_arg_temps[s_n++] = (int)instr->temp_src1;
                }
                if (s_n < s_arg_count && s_n < 2 && instr->temp_src2 != TEMP_NONE) {
                    s_arg_temps[s_n++] = (int)instr->temp_src2;
                }
                for (int a = 2; a < s_arg_count && s_n < 5; a++) {
                    size_t ca_idx = i + 1 + (a - 2);
                    if (ca_idx >= ir_get_count(c)) break;
                    const Instr *ca_instr = ir_get(c, ca_idx);
                    if (ca_instr->op != OP_CALL_ARG) break;
                    if (ca_instr->cond != 0) continue; /* clone args are integer */
                    s_arg_temps[s_n++] = (int)ca_instr->temp_src1;
                }
                BE(c)->core.emit_clone(c, s_n, s_arg_temps);
                break;
            }

            case OP_FMOV_IMM: {
                /* Load float literal via RIP-relative offset in rodata */
                size_t rodata_offset = (size_t)instr->imm64;
                if (BE(c)->core.emit_load_fp_rodata) {
                    BE(c)->core.emit_load_fp_rodata(c, phys_dst, rodata_offset);
                }
                break;
            }

            case OP_FLOAD:
                if (BE(c)->core.emit_load_fp) {
                    BE(c)->core.emit_load_fp(c, phys_dst, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, (int32_t)instr->imm64));
                }
                break;

            case OP_FSTORE:
                if (BE(c)->core.emit_store_fp) {
                    BE(c)->core.emit_store_fp(c, phys_src1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, (int32_t)instr->imm64));
                }
                break;

            /* x87 80-bit extended ops for long-double ABI interop (x86-64 SysV).
             * The x87 stack is implicit: each FLD pushes, each FSTP pops. */
            case OP_FLD_M64REAL: {
                /* fld m64real [base + disp]: DD /0 */
                if (c->isa != ISA_X86_64) break;
                int base = zero_cc_frame_base_reg(c);
                int32_t disp = zero_cc_frame_disp(c, (int32_t)instr->imm64);
                x86_emit_x87_fld_m64real(c, base, disp);
                break;
            }
            case OP_FSTP_M64REAL: {
                /* fstp m64real [base + disp]: DD /3 */
                if (c->isa != ISA_X86_64) break;
                int base = zero_cc_frame_base_reg(c);
                int32_t disp = zero_cc_frame_disp(c, (int32_t)instr->imm64);
                x86_emit_x87_fstp_m64real(c, base, disp);
                break;
            }
            case OP_FSTP_M80REAL: {
                /* fstp m80real [base + disp]: DB /7 */
                if (c->isa != ISA_X86_64) break;
                int base = zero_cc_frame_base_reg(c);
                int32_t disp = zero_cc_frame_disp(c, (int32_t)instr->imm64);
                x86_emit_x87_fstp_m80real(c, base, disp);
                break;
            }

            case OP_FADD:
                if (BE(c)->core.emit_fp_add) {
                    BE(c)->core.emit_fp_add(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_FSUB:
                if (BE(c)->core.emit_fp_sub) {
                    BE(c)->core.emit_fp_sub(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_FMUL:
                if (BE(c)->core.emit_fp_mul) {
                    BE(c)->core.emit_fp_mul(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_FDIV:
                if (BE(c)->core.emit_fp_div) {
                    BE(c)->core.emit_fp_div(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_FMOV:
                if (BE(c)->core.emit_fp_mov) {
                    BE(c)->core.emit_fp_mov(c, phys_dst, phys_src1);
                }
                break;

            /* =========================================================================
             * Vector Instruction Emission (SSE2/NEON/RVV)
             * ========================================================================= */

            case OP_VLOAD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vload_asm)) {
                    /* Assembly mode: emit textual assembly */
                    BE(c)->simd128->emit_vload_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vload)) {
                    /* JIT binary mode: emit machine code directly */
                    BE(c)->simd128->emit_vload(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_VLOADSS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vload_asm)) {
                    BE(c)->simd128->emit_vload_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vloadss) {
                    /* Scalar 4-byte float load (movss) */
                    BE(c)->core.emit_vloadss(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_VLOADSD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vload_asm)) {
                    BE(c)->simd128->emit_vload_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vloadsd) {
                    /* Scalar 8-byte float load (movsd) */
                    BE(c)->core.emit_vloadsd(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_VSTORE:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vstore_asm)) {
                    /* Assembly mode: emit textual assembly: emit_vstore_asm(c, src_val, base, offset, out) */
                    BE(c)->simd128->emit_vstore_asm(c, phys_src2, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vstore)) {
                    /* JIT binary mode: emit machine code directly: emit_vstore(c, src_val, base, offset) */
                    BE(c)->simd128->emit_vstore(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_VSTORESS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vstore_asm)) {
                    BE(c)->simd128->emit_vstore_asm(c, phys_src2, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vstoress) {
                    /* Scalar 4-byte float store (movss) */
                    BE(c)->core.emit_vstoress(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_VSTORESD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vstore_asm)) {
                    BE(c)->simd128->emit_vstore_asm(c, phys_src2, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vstoredsd) {
                    /* Scalar 8-byte float store (movsd) */
                    BE(c)->core.emit_vstoredsd(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_VADDSS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vaddss_asm)) {
                    BE(c)->simd128->emit_vaddss_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vaddps) {
                    /* Use VADDPS for scalar too (lower 32 bits) */
                    BE(c)->core.emit_vaddps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VSUBSS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vsubss_asm)) {
                    BE(c)->simd128->emit_vsubss_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vsubps) {
                    BE(c)->core.emit_vsubps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VMULSS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vmulss_asm)) {
                    BE(c)->simd128->emit_vmulss_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vmulps) {
                    BE(c)->core.emit_vmulps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VDIVSS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vdivss_asm)) {
                    BE(c)->simd128->emit_vdivss_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vdivps) {
                    BE(c)->core.emit_vdivps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VADDPS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vaddps_asm)) {
                    BE(c)->simd128->emit_vaddps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vaddps) {
                    BE(c)->core.emit_vaddps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VSUBPS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vsubps_asm)) {
                    BE(c)->simd128->emit_vsubps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vsubps) {
                    BE(c)->core.emit_vsubps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VMULPS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vmulps_asm)) {
                    BE(c)->simd128->emit_vmulps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vmulps) {
                    BE(c)->core.emit_vmulps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VDIVPS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vdivps_asm)) {
                    BE(c)->simd128->emit_vdivps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vdivps) {
                    BE(c)->core.emit_vdivps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VADDSD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vaddsd_asm)) {
                    BE(c)->simd128->emit_vaddsd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_fp_add) {
                    BE(c)->core.emit_fp_add(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VSUBSD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vsubsd_asm)) {
                    BE(c)->simd128->emit_vsubsd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_fp_sub) {
                    BE(c)->core.emit_fp_sub(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VMULSD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vmulsd_asm)) {
                    BE(c)->simd128->emit_vmulsd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_fp_mul) {
                    BE(c)->core.emit_fp_mul(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VDIVSD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vdivsd_asm)) {
                    BE(c)->simd128->emit_vdivsd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_fp_div) {
                    BE(c)->core.emit_fp_div(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VADDPD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vaddpd_asm)) {
                    BE(c)->simd128->emit_vaddpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vaddpd) {
                    BE(c)->core.emit_vaddpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VSUBPD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vsubpd_asm)) {
                    BE(c)->simd128->emit_vsubpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vsubpd) {
                    BE(c)->core.emit_vsubpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VMULPD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vmulpd_asm)) {
                    BE(c)->simd128->emit_vmulpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vmulpd) {
                    BE(c)->core.emit_vmulpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VDIVPD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vdivpd_asm)) {
                    BE(c)->simd128->emit_vdivpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vdivpd) {
                    BE(c)->core.emit_vdivpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPADDB:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpaddb_asm)) {
                    BE(c)->simd128->emit_vpaddb_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpaddb) {
                    BE(c)->core.emit_vpaddb(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPSUBB:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpsubb_asm)) {
                    BE(c)->simd128->emit_vpsubb_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpsubb) {
                    BE(c)->core.emit_vpsubb(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPADDW:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpaddw_asm)) {
                    BE(c)->simd128->emit_vpaddw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpaddw) {
                    BE(c)->core.emit_vpaddw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPSUBW:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpsubw_asm)) {
                    BE(c)->simd128->emit_vpsubw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpsubw) {
                    BE(c)->core.emit_vpsubw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPMULLW:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpmullw_asm)) {
                    BE(c)->simd128->emit_vpmullw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpmullw) {
                    BE(c)->core.emit_vpmullw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPADDD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpaddd_asm)) {
                    BE(c)->simd128->emit_vpaddd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpaddd) {
                    BE(c)->core.emit_vpaddd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPSUBD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpsubd_asm)) {
                    BE(c)->simd128->emit_vpsubd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpsubd) {
                    BE(c)->core.emit_vpsubd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VPMULLD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vpmulld_asm)) {
                    BE(c)->simd128->emit_vpmulld_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vpmulld) {
                    BE(c)->core.emit_vpmulld(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VMOVSS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vmovss_asm)) {
                    BE(c)->simd128->emit_vmovss_asm(c, phys_dst, phys_src1, c->asm_out);
                }
                break;

            case OP_VMOVAPS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vmovaps_asm)) {
                    BE(c)->simd128->emit_vmovaps_asm(c, phys_dst, phys_src1, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vmovaps) {
                    BE(c)->core.emit_vmovaps(c, phys_dst, phys_src1);
                }
                break;

            case OP_VMOVAPD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vmovapd_asm)) {
                    BE(c)->simd128->emit_vmovapd_asm(c, phys_dst, phys_src1, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vmovaps) {
                    BE(c)->core.emit_vmovaps(c, phys_dst, phys_src1);
                }
                break;

            case OP_VAND:
            case OP_VANDPS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vandps_asm)) {
                    BE(c)->simd128->emit_vandps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vandps) {
                    BE(c)->core.emit_vandps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VOR:
            case OP_VORPS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vorps_asm)) {
                    BE(c)->simd128->emit_vorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vorps) {
                    BE(c)->core.emit_vorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VXOR:
            case OP_VXORPS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_vxorps_asm)) {
                    BE(c)->simd128->emit_vxorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && BE(c)->core.emit_vxorps) {
                    BE(c)->core.emit_vxorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_VSHUFPS:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_vshufps_asm)) {
                    BE(c)->rvv->emit_vshufps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                }
                break;

            /* =========================================================================
             * 256-bit AVX/AVX2 Instruction Emission
             * ========================================================================= */
            case OP_V256_LOAD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_load_asm)) {
                    BE(c)->simd256->emit_v256_load_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_load)) {
                    BE(c)->simd256->emit_v256_load(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_V256_STORE:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_store_asm)) {
                    BE(c)->simd256->emit_v256_store_asm(c, phys_src2, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_store)) {
                    BE(c)->simd256->emit_v256_store(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_V256_ADDPS:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_addps_asm)) {
                    BE(c)->simd256->emit_v256_addps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_addps)) {
                    BE(c)->simd256->emit_v256_addps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_SUBPS:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_subps_asm)) {
                    BE(c)->simd256->emit_v256_subps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_subps)) {
                    BE(c)->simd256->emit_v256_subps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_MULPS:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_mulps_asm)) {
                    BE(c)->simd256->emit_v256_mulps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_mulps)) {
                    BE(c)->simd256->emit_v256_mulps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_DIVPS:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_divps_asm)) {
                    BE(c)->simd256->emit_v256_divps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_divps)) {
                    BE(c)->simd256->emit_v256_divps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_ADDPD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_addpd_asm)) {
                    BE(c)->simd256->emit_v256_addpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_addpd)) {
                    BE(c)->simd256->emit_v256_addpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_SUBPD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_subpd_asm)) {
                    BE(c)->simd256->emit_v256_subpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_subpd)) {
                    BE(c)->simd256->emit_v256_subpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_MULPD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_mulpd_asm)) {
                    BE(c)->simd256->emit_v256_mulpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_mulpd)) {
                    BE(c)->simd256->emit_v256_mulpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_DIVPD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_divpd_asm)) {
                    BE(c)->simd256->emit_v256_divpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_divpd)) {
                    BE(c)->simd256->emit_v256_divpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_ANDPS:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_andps_asm)) {
                    BE(c)->simd256->emit_v256_andps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_andps)) {
                    BE(c)->simd256->emit_v256_andps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_VORPS:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_vorps_asm)) {
                    BE(c)->simd256->emit_v256_vorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_vorps)) {
                    BE(c)->simd256->emit_v256_vorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_VXORPS:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_vxorps_asm)) {
                    BE(c)->simd256->emit_v256_vxorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_vxorps)) {
                    BE(c)->simd256->emit_v256_vxorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_ZEROUPPER:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_zeroupper_asm)) {
                    BE(c)->simd256->emit_v256_zeroupper_asm(c, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_zeroupper)) {
                    BE(c)->simd256->emit_v256_zeroupper(c);
                }
                break;

            case OP_V256_PADDB:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddb_asm)) {
                    BE(c)->simd256->emit_v256_paddb_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddb)) {
                    BE(c)->simd256->emit_v256_paddb(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PSUBB:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubb_asm)) {
                    BE(c)->simd256->emit_v256_psubb_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubb)) {
                    BE(c)->simd256->emit_v256_psubb(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PADDW:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddw_asm)) {
                    BE(c)->simd256->emit_v256_paddw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddw)) {
                    BE(c)->simd256->emit_v256_paddw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PSUBW:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubw_asm)) {
                    BE(c)->simd256->emit_v256_psubw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubw)) {
                    BE(c)->simd256->emit_v256_psubw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PMULLW:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pmullw_asm)) {
                    BE(c)->simd256->emit_v256_pmullw_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pmullw)) {
                    BE(c)->simd256->emit_v256_pmullw(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PADDD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddd_asm)) {
                    BE(c)->simd256->emit_v256_paddd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddd)) {
                    BE(c)->simd256->emit_v256_paddd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PSUBD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubd_asm)) {
                    BE(c)->simd256->emit_v256_psubd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubd)) {
                    BE(c)->simd256->emit_v256_psubd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PMULLD:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pmulld_asm)) {
                    BE(c)->simd256->emit_v256_pmulld_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pmulld)) {
                    BE(c)->simd256->emit_v256_pmulld(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PADDQ:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddq_asm)) {
                    BE(c)->simd256->emit_v256_paddq_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_paddq)) {
                    BE(c)->simd256->emit_v256_paddq(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PSUBQ:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubq_asm)) {
                    BE(c)->simd256->emit_v256_psubq_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_psubq)) {
                    BE(c)->simd256->emit_v256_psubq(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PAND:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pand_asm)) {
                    BE(c)->simd256->emit_v256_pand_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pand)) {
                    BE(c)->simd256->emit_v256_pand(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_POR:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_por_asm)) {
                    BE(c)->simd256->emit_v256_por_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_por)) {
                    BE(c)->simd256->emit_v256_por(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V256_PXOR:
                if (c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pxor_asm)) {
                    BE(c)->simd256->emit_v256_pxor_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd256 && BE(c)->simd256->emit_v256_pxor)) {
                    BE(c)->simd256->emit_v256_pxor(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            /* =========================================================================
             * 512-bit AVX-512 Instruction Emission
             * ========================================================================= */
            case OP_V512_LOAD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_load_asm)) {
                    BE(c)->avx512->emit_v512_load_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_load)) {
                    BE(c)->avx512->emit_v512_load(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_V512_STORE:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_store_asm)) {
                    BE(c)->avx512->emit_v512_store_asm(c, phys_src2, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_store)) {
                    BE(c)->avx512->emit_v512_store(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_V512_ADDPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_addps_asm)) {
                    BE(c)->avx512->emit_v512_addps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_addps)) {
                    BE(c)->avx512->emit_v512_addps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_SUBPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_subps_asm)) {
                    BE(c)->avx512->emit_v512_subps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_subps)) {
                    BE(c)->avx512->emit_v512_subps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_MULPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mulps_asm)) {
                    BE(c)->avx512->emit_v512_mulps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mulps)) {
                    BE(c)->avx512->emit_v512_mulps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_DIVPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_divps_asm)) {
                    BE(c)->avx512->emit_v512_divps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_divps)) {
                    BE(c)->avx512->emit_v512_divps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_ADDPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_addpd_asm)) {
                    BE(c)->avx512->emit_v512_addpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_addpd)) {
                    BE(c)->avx512->emit_v512_addpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_SUBPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_subpd_asm)) {
                    BE(c)->avx512->emit_v512_subpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_subpd)) {
                    BE(c)->avx512->emit_v512_subpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_MULPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mulpd_asm)) {
                    BE(c)->avx512->emit_v512_mulpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mulpd)) {
                    BE(c)->avx512->emit_v512_mulpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_DIVPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_divpd_asm)) {
                    BE(c)->avx512->emit_v512_divpd_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_divpd)) {
                    BE(c)->avx512->emit_v512_divpd(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_ANDPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_andps_asm)) {
                    BE(c)->avx512->emit_v512_andps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_andps)) {
                    BE(c)->avx512->emit_v512_andps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_VORPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_vorps_asm)) {
                    BE(c)->avx512->emit_v512_vorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_vorps)) {
                    BE(c)->avx512->emit_v512_vorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_V512_VXORPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_vxorps_asm)) {
                    BE(c)->avx512->emit_v512_vxorps_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_vxorps)) {
                    BE(c)->avx512->emit_v512_vxorps(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_KMOVW_TO_K1:
                if (instr->imm != 0 && c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k1_wide_asm)) {
                    BE(c)->avx512->emit_kmov_to_k1_wide_asm(c, phys_src1, (int)instr->imm, c->asm_out);
                } else if (instr->imm != 0 && !c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k1_wide)) {
                    BE(c)->avx512->emit_kmov_to_k1_wide(c, phys_src1, (int)instr->imm);
                } else if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k1_asm)) {
                    BE(c)->avx512->emit_kmov_to_k1_asm(c, phys_src1, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k1)) {
                    BE(c)->avx512->emit_kmov_to_k1(c, phys_src1);
                }
                break;

            case OP_KMOVW_FROM_K1:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_from_k1_asm)) {
                    BE(c)->avx512->emit_kmov_from_k1_asm(c, phys_dst, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_from_k1)) {
                    BE(c)->avx512->emit_kmov_from_k1(c, phys_dst);
                }
                break;

            case OP_KMOVW_TO_K:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k_asm)) {
                    BE(c)->avx512->emit_kmov_to_k_asm(c, (int)instr->imm, phys_src1, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k)) {
                    BE(c)->avx512->emit_kmov_to_k(c, (int)instr->imm, phys_src1);
                }
                break;

            case OP_KMOVW_FROM_K:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_from_k_asm)) {
                    BE(c)->avx512->emit_kmov_from_k_asm(c, phys_dst, (int)(instr->imm & 7), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_from_k)) {
                    BE(c)->avx512->emit_kmov_from_k(c, phys_dst, (int)(instr->imm & 7));
                }
                break;

            case OP_KMOVW_KK:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_kk_asm)) {
                    BE(c)->avx512->emit_kmov_kk_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_kk)) {
                    BE(c)->avx512->emit_kmov_kk(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7));
                }
                break;

            case OP_KANDW:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kand_asm)) {
                    BE(c)->avx512->emit_kand_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kand)) {
                    BE(c)->avx512->emit_kand(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7));
                }
                break;

            case OP_KORW:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kor_asm)) {
                    BE(c)->avx512->emit_kor_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kor)) {
                    BE(c)->avx512->emit_kor(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7));
                }
                break;

            case OP_KXORW:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kxor_asm)) {
                    BE(c)->avx512->emit_kxor_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kxor)) {
                    BE(c)->avx512->emit_kxor(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7));
                }
                break;

            case OP_KNOTW:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_knot_asm)) {
                    BE(c)->avx512->emit_knot_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_knot)) {
                    BE(c)->avx512->emit_knot(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7));
                }
                break;

            case OP_KORTESTW:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kortest_asm)) {
                    BE(c)->avx512->emit_kortest_asm(c, phys_dst, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 3), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_kortest)) {
                    BE(c)->avx512->emit_kortest(c, phys_dst, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 3));
                }
                break;

            case OP_V512_BLENDPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_blendps_asm)) {
                    BE(c)->avx512->emit_v512_blendps_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_blendps)) {
                    BE(c)->avx512->emit_v512_blendps(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
                }
                break;

            case OP_V512_BLENDPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_blendpd_asm)) {
                    BE(c)->avx512->emit_v512_blendpd_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_blendpd)) {
                    BE(c)->avx512->emit_v512_blendpd(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
                }
                break;

            case OP_V512_MASK_LOAD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_load_asm)) {
                    BE(c)->avx512->emit_v512_mask_load_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->cond, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_load)) {
                    BE(c)->avx512->emit_v512_mask_load(c, phys_dst, phys_src1, instr->imm, (int)instr->cond);
                }
                break;

            case OP_V512_MASK_STORE:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_store_asm)) {
                    BE(c)->avx512->emit_v512_mask_store_asm(c, phys_src2, phys_src1, instr->imm, (int)instr->cond, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_store)) {
                    BE(c)->avx512->emit_v512_mask_store(c, phys_src2, phys_src1, instr->imm, (int)instr->cond);
                }
                break;

            case OP_V512_MASK_ADDPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_addps_asm)) {
                    BE(c)->avx512->emit_v512_mask_addps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_addps)) {
                    BE(c)->avx512->emit_v512_mask_addps(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_SUBPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_subps_asm)) {
                    BE(c)->avx512->emit_v512_mask_subps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_subps)) {
                    BE(c)->avx512->emit_v512_mask_subps(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_MULPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_mulps_asm)) {
                    BE(c)->avx512->emit_v512_mask_mulps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_mulps)) {
                    BE(c)->avx512->emit_v512_mask_mulps(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_DIVPS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_divps_asm)) {
                    BE(c)->avx512->emit_v512_mask_divps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_divps)) {
                    BE(c)->avx512->emit_v512_mask_divps(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_ADDPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_addpd_asm)) {
                    BE(c)->avx512->emit_v512_mask_addpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_addpd)) {
                    BE(c)->avx512->emit_v512_mask_addpd(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_SUBPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_subpd_asm)) {
                    BE(c)->avx512->emit_v512_mask_subpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_subpd)) {
                    BE(c)->avx512->emit_v512_mask_subpd(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_MULPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_mulpd_asm)) {
                    BE(c)->avx512->emit_v512_mask_mulpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_mulpd)) {
                    BE(c)->avx512->emit_v512_mask_mulpd(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_MASK_DIVPD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_divpd_asm)) {
                    BE(c)->avx512->emit_v512_mask_divpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_divpd)) {
                    BE(c)->avx512->emit_v512_mask_divpd(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_V512_CMP_MASK:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_cmp_mask_asm)) {
                    BE(c)->avx512->emit_v512_cmp_mask_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->cond, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_cmp_mask)) {
                    BE(c)->avx512->emit_v512_cmp_mask(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->cond);
                }
                break;

#define LOWER_V512_BINOP(OPCODE, FN) \
            case OPCODE: \
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_##FN##_asm)) { \
                    BE(c)->avx512->emit_##FN##_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, c->asm_out); \
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_##FN)) { \
                    BE(c)->avx512->emit_##FN(c, phys_dst, phys_src1, phys_src2, (int)instr->cond); \
                } \
                break;

            LOWER_V512_BINOP(OP_V512_PADDD, v512_paddd)
            LOWER_V512_BINOP(OP_V512_PSUBD, v512_psubd)
            LOWER_V512_BINOP(OP_V512_PMULLD, v512_pmulld)
            LOWER_V512_BINOP(OP_V512_PADDQ, v512_paddq)
            LOWER_V512_BINOP(OP_V512_PSUBQ, v512_psubq)
            LOWER_V512_BINOP(OP_V512_PMULLQ, v512_pmullq)
            LOWER_V512_BINOP(OP_V512_PANDD, v512_pandd)
            LOWER_V512_BINOP(OP_V512_PORD, v512_pord)
            LOWER_V512_BINOP(OP_V512_PXORD, v512_pxord)
            LOWER_V512_BINOP(OP_V512_PANDND, v512_pandnd)
            LOWER_V512_BINOP(OP_V512_PADDB, v512_paddb)
            LOWER_V512_BINOP(OP_V512_PSUBB, v512_psubb)
            LOWER_V512_BINOP(OP_V512_PADDW, v512_paddw)
            LOWER_V512_BINOP(OP_V512_PSUBW, v512_psubw)
            LOWER_V512_BINOP(OP_V512_PMULLW, v512_pmullw)
            LOWER_V512_BINOP(OP_V512_PMINSD, v512_pminsd)
            LOWER_V512_BINOP(OP_V512_PMAXSD, v512_pmaxsd)
            LOWER_V512_BINOP(OP_V512_PMINUD, v512_pminud)
            LOWER_V512_BINOP(OP_V512_PMAXUD, v512_pmaxud)
            LOWER_V512_BINOP(OP_V512_PERMD, v512_permd)
            LOWER_V512_BINOP(OP_V512_PERMPS, v512_permps)
            LOWER_V512_BINOP(OP_V512_MINPS, v512_minps)
            LOWER_V512_BINOP(OP_V512_MAXPS, v512_maxps)
            LOWER_V512_BINOP(OP_V512_MINPD, v512_minpd)
            LOWER_V512_BINOP(OP_V512_MAXPD, v512_maxpd)
            LOWER_V512_BINOP(OP_V512_PMINSQ, v512_pminsq)
            LOWER_V512_BINOP(OP_V512_PMAXSQ, v512_pmaxsq)
            LOWER_V512_BINOP(OP_V512_PMINUQ, v512_pminuq)
            LOWER_V512_BINOP(OP_V512_PMAXUQ, v512_pmaxuq)
            LOWER_V512_BINOP(OP_V512_PSLLVD, v512_psllvd)
            LOWER_V512_BINOP(OP_V512_PSRLVD, v512_psrlvd)
            LOWER_V512_BINOP(OP_V512_PSRAVD, v512_psravd)
            LOWER_V512_BINOP(OP_V512_PSLLVQ, v512_psllvq)
            LOWER_V512_BINOP(OP_V512_PSRLVQ, v512_psrlvq)
            LOWER_V512_BINOP(OP_V512_PSRAVQ, v512_psravq)
            LOWER_V512_BINOP(OP_V512_CVTNE2PS2BF16, v512_cvtne2ps2bf16)
            LOWER_V512_BINOP(OP_V512_DPBF16PS, v512_dpbf16ps)
            LOWER_V512_BINOP(OP_V512_FMADD231PH, v512_fmadd231ph)
            LOWER_V512_BINOP(OP_V512_COMIEQSH, v512_comieqsh)
            LOWER_V512_BINOP(OP_V512_COMILTSH, v512_comiltsh)
            LOWER_V512_BINOP(OP_V512_COMILESH, v512_comilesh)
            LOWER_V512_BINOP(OP_V512_COMIGTSH, v512_comigtsh)
            LOWER_V512_BINOP(OP_V512_COMIGESH, v512_comigesh)
            LOWER_V512_BINOP(OP_V512_COMINEQSH, v512_comineqsh)
            LOWER_V512_BINOP(OP_V512_CVTSI2SH, v512_cvtsi2sh)
            LOWER_V512_BINOP(OP_V512_CVTSI642SH, v512_cvtsi642sh)
            LOWER_V512_BINOP(OP_V512_CVTSH2SI, v512_cvtsh2si)
            LOWER_V512_BINOP(OP_V512_CVTSH2SI64, v512_cvtsh2si64)
            LOWER_V512_BINOP(OP_V512_CVTTSH2SI, v512_cvttsh2si)
            LOWER_V512_BINOP(OP_V512_CVTTSH2SI64, v512_cvttsh2si64)
            LOWER_V512_BINOP(OP_V512_ADDSH, v512_addsh)
            LOWER_V512_BINOP(OP_V512_SUBSH, v512_subsh)
            LOWER_V512_BINOP(OP_V512_MULSH, v512_mulsh)
            LOWER_V512_BINOP(OP_V512_DIVSH, v512_divsh)
            LOWER_V512_BINOP(OP_V512_MINSH, v512_minsh)
            LOWER_V512_BINOP(OP_V512_MAXSH, v512_maxsh)
            LOWER_V512_BINOP(OP_V512_SQRTSH, v512_sqrtsh)
            LOWER_V512_BINOP(OP_V512_CVTSS2SH, v512_cvtss2sh)
            LOWER_V512_BINOP(OP_V512_CVTSH2SS, v512_cvtsh2ss)
            LOWER_V512_BINOP(OP_V512_CVTSD2SH, v512_cvtsd2sh)
            LOWER_V512_BINOP(OP_V512_CVTSH2SD, v512_cvtsh2sd)
            LOWER_V512_BINOP(OP_V512_FMADD132SH, v512_fmadd132sh)
            LOWER_V512_BINOP(OP_V512_FMSUB132SH, v512_fmsub132sh)
            LOWER_V512_BINOP(OP_V512_FNMADD132SH, v512_fnmadd132sh)
            LOWER_V512_BINOP(OP_V512_FNMSUB132SH, v512_fnmsub132sh)
            LOWER_V512_BINOP(OP_V512_FMADDCPH, v512_fmaddcph)
            LOWER_V512_BINOP(OP_V512_FCMADDCPH, v512_fcmaddcph)
            LOWER_V512_BINOP(OP_V512_MULCPH, v512_mulcph)
            LOWER_V512_BINOP(OP_V512_CMULCPH, v512_cmulcph)
            LOWER_V512_BINOP(OP_V512_MAXPH, v512_maxph)
            LOWER_V512_BINOP(OP_V512_MINPH, v512_minph)
            LOWER_V512_BINOP(OP_V512_DIVPH, v512_divph)
            LOWER_V512_BINOP(OP_V512_MULPH, v512_mulph)
            LOWER_V512_BINOP(OP_V512_SUBPH, v512_subph)
            LOWER_V512_BINOP(OP_V512_ADDPH, v512_addph)
            LOWER_V512_BINOP(OP_V512_PERMI2B, v512_permi2b)
            LOWER_V512_BINOP(OP_V512_PERMT2B, v512_permt2b)
            LOWER_V512_BINOP(OP_V512_MULTISHIFTQB, v512_multishiftqb)
            LOWER_V512_BINOP(OP_V512_PERMB, v512_permb)
            LOWER_V512_BINOP(OP_V512_DPWSSDS, v512_dpwssds)
            LOWER_V512_BINOP(OP_V512_DPWSSD, v512_dpwssd)
            LOWER_V512_BINOP(OP_V512_DPBUSDS, v512_dpbusds)
            LOWER_V512_BINOP(OP_V512_DPBUSD, v512_dpbusd)
#undef LOWER_V512_BINOP

#define LOWER_V512_UNOP(OPCODE, FN) \
            case OPCODE: \
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_##FN##_asm)) { \
                    BE(c)->avx512->emit_##FN##_asm(c, phys_dst, phys_src1, (int)instr->cond, c->asm_out); \
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_##FN)) { \
                    BE(c)->avx512->emit_##FN(c, phys_dst, phys_src1, (int)instr->cond); \
                } \
                break;

            LOWER_V512_UNOP(OP_V512_CONFLICTD, v512_conflictd)
            LOWER_V512_UNOP(OP_V512_CONFLICTQ, v512_conflictq)
            LOWER_V512_UNOP(OP_V512_CVTDQ2PS, v512_cvtdq2ps)
            LOWER_V512_UNOP(OP_V512_CVTPS2DQ, v512_cvtps2dq)
            LOWER_V512_UNOP(OP_V512_CVTTPS2DQ, v512_cvttps2dq)
            LOWER_V512_UNOP(OP_V512_SQRTPS, v512_sqrtps)
            LOWER_V512_UNOP(OP_V512_SQRTPD, v512_sqrtpd)
            LOWER_V512_UNOP(OP_V512_PABSD, v512_pabsd)
            LOWER_V512_UNOP(OP_V512_PABSQ, v512_pabsq)
            LOWER_V512_UNOP(OP_V512_CVTNEPS2BF16, v512_cvtneps2bf16)
            LOWER_V512_UNOP(OP_V512_SQRTPH, v512_sqrtph)
            LOWER_V512_UNOP(OP_V512_CVTPS2PHX, v512_cvtps2phx)
            LOWER_V512_UNOP(OP_V512_CVTPH2PSX, v512_cvtph2psx)
            LOWER_V512_UNOP(OP_V512_CVTW2PH, v512_cvtw2ph)
            LOWER_V512_UNOP(OP_V512_CVTPH2W, v512_cvtph2w)
            LOWER_V512_UNOP(OP_V512_CVTTPH2W, v512_cvttph2w)
            LOWER_V512_UNOP(OP_V512_POPCNTQ, v512_popcntq)
            LOWER_V512_UNOP(OP_V512_POPCNTD, v512_popcntd)
            LOWER_V512_UNOP(OP_V512_COMPRESSW, v512_compressw)
            LOWER_V512_UNOP(OP_V512_COMPRESSB, v512_compressb)
            LOWER_V512_UNOP(OP_V512_EXPANDW, v512_expandw)
            LOWER_V512_UNOP(OP_V512_EXPANDB, v512_expandb)
            LOWER_V512_UNOP(OP_V512_EXPANDD, v512_expandd)
            LOWER_V512_UNOP(OP_V512_EXPANDQ, v512_expandq)
            LOWER_V512_UNOP(OP_V512_COMPRESSD, v512_compressd)
            LOWER_V512_UNOP(OP_V512_COMPRESSQ, v512_compressq)
#undef LOWER_V512_UNOP

            case OP_V512_GATHERDPS:
            case OP_V512_PGATHERDD:
            case OP_V512_GATHERQPD:
            case OP_V512_PGATHERQQ: {
                int op_type = 0;
                if (instr->op == OP_V512_PGATHERDD) op_type = 1;
                else if (instr->op == OP_V512_GATHERQPD) op_type = 2;
                else if (instr->op == OP_V512_PGATHERQQ) op_type = 3;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_gather_asm)) {
                    BE(c)->avx512->emit_v512_gather_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_gather)) {
                    BE(c)->avx512->emit_v512_gather(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type);
                }
                break;
            }

            case OP_V512_SCATTERDPS:
            case OP_V512_PSCATTERDD:
            case OP_V512_SCATTERQPD:
            case OP_V512_PSCATTERQQ: {
                int op_type = 0;
                if (instr->op == OP_V512_PSCATTERDD) op_type = 1;
                else if (instr->op == OP_V512_SCATTERQPD) op_type = 2;
                else if (instr->op == OP_V512_PSCATTERQQ) op_type = 3;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_scatter_asm)) {
                    BE(c)->avx512->emit_v512_scatter_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_scatter)) {
                    BE(c)->avx512->emit_v512_scatter(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type);
                }
                break;
            }

            case OP_V512_BROADCASTSS:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_broadcastss_asm)) {
                    BE(c)->avx512->emit_v512_broadcastss_asm(c, phys_dst, phys_src1, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_broadcastss)) {
                    BE(c)->avx512->emit_v512_broadcastss(c, phys_dst, phys_src1);
                }
                break;

            case OP_V512_BROADCASTSD:
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_broadcastsd_asm)) {
                    BE(c)->avx512->emit_v512_broadcastsd_asm(c, phys_dst, phys_src1, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_broadcastsd)) {
                    BE(c)->avx512->emit_v512_broadcastsd(c, phys_dst, phys_src1);
                }
                break;

            case OP_V512_ADDPS_ROUND: case OP_V512_SUBPS_ROUND: case OP_V512_MULPS_ROUND: case OP_V512_DIVPS_ROUND: {
                int op_type = (instr->op == OP_V512_SUBPS_ROUND) ? 1 : ((instr->op == OP_V512_MULPS_ROUND) ? 2 : ((instr->op == OP_V512_DIVPS_ROUND) ? 3 : 0));
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_round_ps_asm)) {
                    BE(c)->avx512->emit_v512_round_ps_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_round_ps)) {
                    BE(c)->avx512->emit_v512_round_ps(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type);
                }
                break;
            }

            case OP_V512_ADDPD_ROUND: case OP_V512_SUBPD_ROUND: case OP_V512_MULPD_ROUND: case OP_V512_DIVPD_ROUND: {
                int op_type = (instr->op == OP_V512_SUBPD_ROUND) ? 1 : ((instr->op == OP_V512_MULPD_ROUND) ? 2 : ((instr->op == OP_V512_DIVPD_ROUND) ? 3 : 0));
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_round_pd_asm)) {
                    BE(c)->avx512->emit_v512_round_pd_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_round_pd)) {
                    BE(c)->avx512->emit_v512_round_pd(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type);
                }
                break;
            }

            case OP_V512_ADDPS_BCAST: case OP_V512_SUBPS_BCAST: case OP_V512_MULPS_BCAST: case OP_V512_DIVPS_BCAST: {
                int op_type = (instr->op == OP_V512_SUBPS_BCAST) ? 1 : ((instr->op == OP_V512_MULPS_BCAST) ? 2 : ((instr->op == OP_V512_DIVPS_BCAST) ? 3 : 0));
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_bcast_arith_asm)) {
                    BE(c)->avx512->emit_v512_bcast_arith_asm(c, phys_dst, phys_src1, phys_src2, 0, op_type, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_bcast_arith)) {
                    BE(c)->avx512->emit_v512_bcast_arith(c, phys_dst, phys_src1, phys_src2, 0, op_type);
                }
                break;
            }

            case OP_V512_ADDPD_BCAST: case OP_V512_SUBPD_BCAST: case OP_V512_MULPD_BCAST: case OP_V512_DIVPD_BCAST: {
                int op_type = (instr->op == OP_V512_SUBPD_BCAST) ? 1 : ((instr->op == OP_V512_MULPD_BCAST) ? 2 : ((instr->op == OP_V512_DIVPD_BCAST) ? 3 : 0));
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_bcast_arith_asm)) {
                    BE(c)->avx512->emit_v512_bcast_arith_asm(c, phys_dst, phys_src1, phys_src2, 1, op_type, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_v512_bcast_arith)) {
                    BE(c)->avx512->emit_v512_bcast_arith(c, phys_dst, phys_src1, phys_src2, 1, op_type);
                }
                break;
            }

            case OP_V128_MASK_ADDPS: case OP_V128_MASK_SUBPS: case OP_V128_MASK_MULPS: case OP_V128_MASK_DIVPS:
            case OP_V128_MASK_ADDPD: case OP_V128_MASK_SUBPD: case OP_V128_MASK_MULPD: case OP_V128_MASK_DIVPD:
            case OP_V256_MASK_ADDPS: case OP_V256_MASK_SUBPS: case OP_V256_MASK_MULPS: case OP_V256_MASK_DIVPS:
            case OP_V256_MASK_ADDPD: case OP_V256_MASK_SUBPD: case OP_V256_MASK_MULPD: case OP_V256_MASK_DIVPD: {
                int vl = (instr->op >= OP_V256_MASK_ADDPS) ? 1 : 0;
                int is_double = (instr->op >= OP_V128_MASK_ADDPD && instr->op <= OP_V128_MASK_DIVPD) ||
                                (instr->op >= OP_V256_MASK_ADDPD && instr->op <= OP_V256_MASK_DIVPD);
                int op_type = 0;
                if (instr->op == OP_V128_MASK_SUBPS || instr->op == OP_V128_MASK_SUBPD ||
                    instr->op == OP_V256_MASK_SUBPS || instr->op == OP_V256_MASK_SUBPD) op_type = 1;
                else if (instr->op == OP_V128_MASK_MULPS || instr->op == OP_V128_MASK_MULPD ||
                         instr->op == OP_V256_MASK_MULPS || instr->op == OP_V256_MASK_MULPD) op_type = 2;
                else if (instr->op == OP_V128_MASK_DIVPS || instr->op == OP_V128_MASK_DIVPD ||
                         instr->op == OP_V256_MASK_DIVPS || instr->op == OP_V256_MASK_DIVPD) op_type = 3;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_arith_asm)) {
                    BE(c)->avx512->emit_vl_mask_arith_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, is_double, op_type, vl, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_arith)) {
                    BE(c)->avx512->emit_vl_mask_arith(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, is_double, op_type, vl);
                }
                break;
            }

            case OP_V128_MASK_PINT: case OP_V256_MASK_PINT: {
                int vl = (instr->op == OP_V256_MASK_PINT) ? 1 : 0;
                int alu = (int)(instr->imm & 0xF);
                int iesz = (instr->imm & 0x40) ? 1 : (instr->imm & 0x80) ? 2 : (instr->imm & 0x10) ? 8 : 4;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_int_asm)) {
                    BE(c)->avx512->emit_vl_mask_int_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, alu, iesz, vl, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_int)) {
                    BE(c)->avx512->emit_vl_mask_int(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, alu, iesz, vl);
                }
                break;
            }

            case OP_V128_CMP_MASK: case OP_V256_CMP_MASK: {
                int vl = (instr->op == OP_V256_CMP_MASK) ? 1 : 0;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_cmp_mask_asm)) {
                    BE(c)->avx512->emit_vl_cmp_mask_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, (int)instr->cond, vl, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_cmp_mask)) {
                    BE(c)->avx512->emit_vl_cmp_mask(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, (int)instr->cond, vl);
                }
                break;
            }

            case OP_V128_BLEND: case OP_V256_BLEND: {
                int vl = (instr->op == OP_V256_BLEND) ? 1 : 0;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_blend_asm)) {
                    BE(c)->avx512->emit_vl_blend_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, vl, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_blend)) {
                    BE(c)->avx512->emit_vl_blend(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, vl);
                }
                break;
            }

            case OP_V128_MASK_LOAD: case OP_V256_MASK_LOAD: {
                int vl = (instr->op == OP_V256_MASK_LOAD) ? 1 : 0;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_load_asm)) {
                    BE(c)->avx512->emit_vl_mask_load_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->cond, vl, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_load)) {
                    BE(c)->avx512->emit_vl_mask_load(c, phys_dst, phys_src1, instr->imm, (int)instr->cond, vl);
                }
                break;
            }

            case OP_V128_MASK_STORE: case OP_V256_MASK_STORE: {
                int vl = (instr->op == OP_V256_MASK_STORE) ? 1 : 0;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_store_asm)) {
                    BE(c)->avx512->emit_vl_mask_store_asm(c, phys_src2, phys_src1, instr->imm, (int)instr->cond, vl, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_store)) {
                    BE(c)->avx512->emit_vl_mask_store(c, phys_src2, phys_src1, instr->imm, (int)instr->cond, vl);
                }
                break;
            }

            case OP_V128_ADDPS_BCAST: case OP_V128_SUBPS_BCAST: case OP_V128_MULPS_BCAST: case OP_V128_DIVPS_BCAST:
            case OP_V128_ADDPD_BCAST: case OP_V128_SUBPD_BCAST: case OP_V128_MULPD_BCAST: case OP_V128_DIVPD_BCAST:
            case OP_V256_ADDPS_BCAST: case OP_V256_SUBPS_BCAST: case OP_V256_MULPS_BCAST: case OP_V256_DIVPS_BCAST:
            case OP_V256_ADDPD_BCAST: case OP_V256_SUBPD_BCAST: case OP_V256_MULPD_BCAST: case OP_V256_DIVPD_BCAST: {
                int vl = (instr->op >= OP_V256_ADDPS_BCAST) ? 1 : 0;
                int is_double = (instr->op >= OP_V128_ADDPD_BCAST && instr->op <= OP_V128_DIVPD_BCAST) ||
                                (instr->op >= OP_V256_ADDPD_BCAST && instr->op <= OP_V256_DIVPD_BCAST);
                int op_type = 0;
                if (instr->op == OP_V128_SUBPS_BCAST || instr->op == OP_V128_SUBPD_BCAST ||
                    instr->op == OP_V256_SUBPS_BCAST || instr->op == OP_V256_SUBPD_BCAST) op_type = 1;
                else if (instr->op == OP_V128_MULPS_BCAST || instr->op == OP_V128_MULPD_BCAST ||
                         instr->op == OP_V256_MULPS_BCAST || instr->op == OP_V256_MULPD_BCAST) op_type = 2;
                else if (instr->op == OP_V128_DIVPS_BCAST || instr->op == OP_V128_DIVPD_BCAST ||
                         instr->op == OP_V256_DIVPS_BCAST || instr->op == OP_V256_DIVPD_BCAST) op_type = 3;
                if (c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_bcast_arith_asm)) {
                    BE(c)->avx512->emit_vl_bcast_arith_asm(c, phys_dst, phys_src1, phys_src2, is_double, op_type, vl, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->avx512 && BE(c)->avx512->emit_vl_bcast_arith)) {
                    BE(c)->avx512->emit_vl_bcast_arith(c, phys_dst, phys_src1, phys_src2, is_double, op_type, vl);
                }
                break;
            }

            /* ARM SVE Scalable Vector Extension (Sprint 203) */
            case OP_SVE_PTRUE:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_ptrue_asm)) {
                    BE(c)->sve->emit_sve_ptrue_asm(c, instr->cond & 0xF, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_ptrue)) {
                    BE(c)->sve->emit_sve_ptrue(c, instr->cond & 0xF, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_PFALSE:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_pfalse_asm)) {
                    BE(c)->sve->emit_sve_pfalse_asm(c, instr->cond & 0xF, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_pfalse)) {
                    BE(c)->sve->emit_sve_pfalse(c, instr->cond & 0xF);
                }
                break;
            case OP_SVE_WHILELT:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_whilelt_asm)) {
                    BE(c)->sve->emit_sve_whilelt_asm(c, instr->cond & 0xF, instr->imm, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_whilelt)) {
                    BE(c)->sve->emit_sve_whilelt(c, instr->cond & 0xF, instr->imm, phys_src1, phys_src2);
                }
                break;
            case OP_SVE_CNT:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_cnt_asm)) {
                    BE(c)->sve->emit_sve_cnt_asm(c, phys_dst, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_cnt)) {
                    BE(c)->sve->emit_sve_cnt(c, phys_dst, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_LD1:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_ld1_asm)) {
                    BE(c)->sve->emit_sve_ld1_asm(c, phys_dst, instr->cond & 7, phys_src1, 0, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_ld1)) {
                    BE(c)->sve->emit_sve_ld1(c, phys_dst, instr->cond & 7, phys_src1, 0, instr->imm);
                }
                break;
            case OP_SVE_ST1:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_st1_asm)) {
                    BE(c)->sve->emit_sve_st1_asm(c, phys_src2, instr->cond & 7, phys_src1, 0, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_st1)) {
                    BE(c)->sve->emit_sve_st1(c, phys_src2, instr->cond & 7, phys_src1, 0, instr->imm);
                }
                break;
            case OP_SVE_PSTORE: case OP_SVE_PLOAD:
                zc_sve_pred_mem_emit(c, instr, phys_src1, c->emit_asm ? c->asm_out : NULL);
                break;
            case OP_SVE_ADD:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_add_asm)) {
                    BE(c)->sve->emit_sve_add_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_add)) {
                    BE(c)->sve->emit_sve_add(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_SUB:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_sub_asm)) {
                    BE(c)->sve->emit_sve_sub_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_sub)) {
                    BE(c)->sve->emit_sve_sub(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_MUL:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_mul_asm)) {
                    BE(c)->sve->emit_sve_mul_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_mul)) {
                    BE(c)->sve->emit_sve_mul(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_DIV:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_div_asm)) {
                    BE(c)->sve->emit_sve_div_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_div)) {
                    BE(c)->sve->emit_sve_div(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_AND:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_and_asm)) {
                    BE(c)->sve->emit_sve_and_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_and)) {
                    BE(c)->sve->emit_sve_and(c, phys_dst, phys_src1, phys_src2);
                }
                break;
            case OP_SVE_ORR:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_orr_asm)) {
                    BE(c)->sve->emit_sve_orr_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_orr)) {
                    BE(c)->sve->emit_sve_orr(c, phys_dst, phys_src1, phys_src2);
                }
                break;
            case OP_SVE_EOR:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_eor_asm)) {
                    BE(c)->sve->emit_sve_eor_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_eor)) {
                    BE(c)->sve->emit_sve_eor(c, phys_dst, phys_src1, phys_src2);
                }
                break;
            case OP_SVE_CMP:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_cmp_asm)) {
                    BE(c)->sve->emit_sve_cmp_asm(c, (instr->cond >> 4) & 0xF, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 1), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_cmp)) {
                    BE(c)->sve->emit_sve_cmp(c, (instr->cond >> 4) & 0xF, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 1));
                }
                break;
            case OP_SVE_ADDV:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_addv_asm)) {
                    BE(c)->sve->emit_sve_addv_asm(c, phys_dst, instr->cond & 7, phys_src1, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_addv)) {
                    BE(c)->sve->emit_sve_addv(c, phys_dst, instr->cond & 7, phys_src1, instr->imm, (int)instr->imm64);
                }
                break;
            case OP_SVE_QADD:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_qadd_asm)) {
                    BE(c)->sve->emit_sve_qadd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_qadd)) {
                    BE(c)->sve->emit_sve_qadd(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;
            case OP_SVE_QSUB:
                if (c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_qsub_asm)) {
                    BE(c)->sve->emit_sve_qsub_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->sve && BE(c)->sve->emit_sve_qsub)) {
                    BE(c)->sve->emit_sve_qsub(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            /* RISC-V Vector Extension (RVV 1.0 - Sprint 204) */
            case OP_RVV_VSETVLI:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsetvli_asm)) {
                    BE(c)->rvv->emit_rvv_vsetvli_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsetvli)) {
                    BE(c)->rvv->emit_rvv_vsetvli(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VLE:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vle_asm)) {
                    BE(c)->rvv->emit_rvv_vle_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vle)) {
                    BE(c)->rvv->emit_rvv_vle(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VSE:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vse_asm)) {
                    BE(c)->rvv->emit_rvv_vse_asm(c, phys_src2, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vse)) {
                    BE(c)->rvv->emit_rvv_vse(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VLSE:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vlse_asm)) {
                    BE(c)->rvv->emit_rvv_vlse_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vlse)) {
                    BE(c)->rvv->emit_rvv_vlse(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_RVV_VSSE:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsse_asm)) {
                    BE(c)->rvv->emit_rvv_vsse_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsse)) {
                    BE(c)->rvv->emit_rvv_vsse(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_RVV_VLUXEI:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vluxei_asm)) {
                    BE(c)->rvv->emit_rvv_vluxei_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vluxei)) {
                    BE(c)->rvv->emit_rvv_vluxei(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_RVV_VSUXEI:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsuxei_asm)) {
                    BE(c)->rvv->emit_rvv_vsuxei_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsuxei)) {
                    BE(c)->rvv->emit_rvv_vsuxei(c, phys_dst, phys_src1, phys_src2, instr->imm);
                }
                break;

            case OP_RVV_VADD:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vadd_asm)) {
                    BE(c)->rvv->emit_rvv_vadd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vadd)) {
                    BE(c)->rvv->emit_rvv_vadd(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VSUB:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsub_asm)) {
                    BE(c)->rvv->emit_rvv_vsub_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vsub)) {
                    BE(c)->rvv->emit_rvv_vsub(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VMUL:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmul_asm)) {
                    BE(c)->rvv->emit_rvv_vmul_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmul)) {
                    BE(c)->rvv->emit_rvv_vmul(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VDIV:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vdiv_asm)) {
                    BE(c)->rvv->emit_rvv_vdiv_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vdiv)) {
                    BE(c)->rvv->emit_rvv_vdiv(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VAND:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vand_asm)) {
                    BE(c)->rvv->emit_rvv_vand_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vand)) {
                    BE(c)->rvv->emit_rvv_vand(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_RVV_VOR:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vor_asm)) {
                    BE(c)->rvv->emit_rvv_vor_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vor)) {
                    BE(c)->rvv->emit_rvv_vor(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_RVV_VXOR:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vxor_asm)) {
                    BE(c)->rvv->emit_rvv_vxor_asm(c, phys_dst, phys_src1, phys_src2, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vxor)) {
                    BE(c)->rvv->emit_rvv_vxor(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_RVV_VCMP:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vcmp_asm)) {
                    BE(c)->rvv->emit_rvv_vcmp_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 1), c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vcmp)) {
                    BE(c)->rvv->emit_rvv_vcmp(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 1));
                }
                break;

            case OP_RVV_VREDSUM:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vredsum_asm)) {
                    BE(c)->rvv->emit_rvv_vredsum_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vredsum)) {
                    BE(c)->rvv->emit_rvv_vredsum(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_RVV_VMV_V_X:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmv_v_x_asm)) {
                    BE(c)->rvv->emit_rvv_vmv_v_x_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmv_v_x)) {
                    BE(c)->rvv->emit_rvv_vmv_v_x(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VFMV_V_F:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vfmv_v_f_asm)) {
                    BE(c)->rvv->emit_rvv_vfmv_v_f_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vfmv_v_f)) {
                    BE(c)->rvv->emit_rvv_vfmv_v_f(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VMV_X_S:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmv_x_s_asm)) {
                    BE(c)->rvv->emit_rvv_vmv_x_s_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vmv_x_s)) {
                    BE(c)->rvv->emit_rvv_vmv_x_s(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_RVV_VFMV_F_S:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vfmv_f_s_asm)) {
                    BE(c)->rvv->emit_rvv_vfmv_f_s_asm(c, phys_dst, phys_src1, instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_rvv_vfmv_f_s)) {
                    BE(c)->rvv->emit_rvv_vfmv_f_s(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            /* Advanced SIMD Vector Reductions (Sprint 210) */
            case OP_V128_HADD:
                if (zc_sve_hadd_emit(c, instr, phys_dst, phys_src1, c->emit_asm ? c->asm_out : NULL)) break;
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hadd_asm)) BE(c)->simd128->emit_v128_hadd_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, c->asm_out);
                else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hadd)) BE(c)->simd128->emit_v128_hadd(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64);
                break;

            case OP_V128_HMIN:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hmin_asm)) {
                    BE(c)->simd128->emit_v128_hmin_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hmin)) {
                    BE(c)->simd128->emit_v128_hmin(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_HMAX:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hmax_asm)) {
                    BE(c)->simd128->emit_v128_hmax_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_hmax)) {
                    BE(c)->simd128->emit_v128_hmax(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_LOAD_STRIDED:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_load_strided_asm)) {
                    BE(c)->simd128->emit_v128_load_strided_asm(c, phys_dst, phys_src1, (int)instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_load_strided)) {
                    BE(c)->simd128->emit_v128_load_strided(c, phys_dst, phys_src1, (int)instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_STORE_STRIDED:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_store_strided_asm)) {
                    BE(c)->simd128->emit_v128_store_strided_asm(c, phys_src2, phys_src1, (int)instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_store_strided)) {
                    BE(c)->simd128->emit_v128_store_strided(c, phys_src2, phys_src1, (int)instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_GATHER:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_gather_asm)) {
                    BE(c)->simd128->emit_v128_gather_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_gather)) {
                    BE(c)->simd128->emit_v128_gather(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
                }
                break;

            case OP_V128_SCATTER:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_scatter_asm)) {
                    BE(c)->simd128->emit_v128_scatter_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_scatter)) {
                    BE(c)->simd128->emit_v128_scatter(c, phys_dst, phys_src1, phys_src2, (int)instr->imm);
                }
                break;

            case OP_V128_CMP:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_cmp_asm)) {
                    BE(c)->simd128->emit_v128_cmp_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, (int)instr->imm, (int)instr->imm64, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_cmp)) {
                    BE(c)->simd128->emit_v128_cmp(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, (int)instr->imm, (int)instr->imm64);
                }
                break;

            case OP_V128_SELECT: {
                int phys_mask = (instr->imm64 == TEMP_NONE) ? BE(c)->fp_reg : regalloc_get_reg_for_temp(&c->regalloc, (uint32_t)instr->imm64);
                int spill_mask = regalloc_get_spill_slot_for_temp(&c->regalloc, (uint32_t)instr->imm64);
                if (spill_mask >= 0) {
                    int32_t slot_off = spill_base_offset + (spill_mask + 1) * 8;
                    /* Mask temp is VEC class: 16-byte home, see src1 reload. */
                    if ((BE(c)->simd128 && BE(c)->simd128->emit_vload)) {
                        BE(c)->simd128->emit_vload(c, BE(c)->fp_scratch_reg2, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -(slot_off + 8)));
                    }
                    phys_mask = BE(c)->fp_scratch_reg2;
                }
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_select_asm)) {
                    BE(c)->simd128->emit_v128_select_asm(c, phys_dst, phys_src1, phys_src2, phys_mask, (int)instr->imm, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_v128_select)) {
                    BE(c)->simd128->emit_v128_select(c, phys_dst, phys_src1, phys_src2, phys_mask, (int)instr->imm);
                }
                break;
            }

            case OP_VCVT_SI2SS:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_vcvt_si2ss_asm)) {
                    BE(c)->rvv->emit_vcvt_si2ss_asm(c, phys_dst, phys_src1, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_cvtsi2ss)) {
                    BE(c)->simd128->emit_cvtsi2ss(c, phys_dst, phys_src1);
                }
                break;

            case OP_VCVT_SS2SI:
                if (c->emit_asm && (BE(c)->rvv && BE(c)->rvv->emit_vcvt_ss2si_asm)) {
                    BE(c)->rvv->emit_vcvt_ss2si_asm(c, phys_dst, phys_src1, c->asm_out);
                }
                break;

            case OP_CVTSS2SD:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_cvtss2sd_asm)) {
                    BE(c)->simd128->emit_cvtss2sd_asm(c, phys_dst, phys_src1, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_cvtss2sd)) {
                    BE(c)->simd128->emit_cvtss2sd(c, phys_dst, phys_src1);
                }
                break;

            case OP_CVTSD2SS:
                if (c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_cvtsd2ss_asm)) {
                    BE(c)->simd128->emit_cvtsd2ss_asm(c, phys_dst, phys_src1, c->asm_out);
                } else if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_cvtsd2ss)) {
                    BE(c)->simd128->emit_cvtsd2ss(c, phys_dst, phys_src1);
                }
                break;

            /* Sprint 115m: raw 4-byte ABI-float access (no scalar-model
             * conversion) - JIT machine-code path only; the -S path is in
             * asm_emitter.c. */
            case OP_VLOADSS_RAW:
                if (!c->emit_asm && BE(c)->core.emit_vloadss_raw) {
                    BE(c)->core.emit_vloadss_raw(c, phys_dst, phys_src1, instr->imm);
                }
                break;

            case OP_VSTORESS_RAW:
                if (!c->emit_asm && BE(c)->core.emit_vstoress_raw) {
                    BE(c)->core.emit_vstoress_raw(c, phys_src2, phys_src1, instr->imm);
                }
                break;

            case OP_CVTTSD2SS:
                if (!c->emit_asm && (BE(c)->simd128 && BE(c)->simd128->emit_cvttsd2ss)) {
                    BE(c)->simd128->emit_cvttsd2ss(c, phys_dst, phys_src1);
                }
                break;

            case OP_VCMPSS:
                if ((BE(c)->simd128 && BE(c)->simd128->emit_vcmpss_asm)) {
                    BE(c)->simd128->emit_vcmpss_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, c->asm_out);
                }
                break;

            case OP_LEA_RIP: {
                /* LEA RIP-relative for string literals */
                size_t rodata_offset = (size_t)instr->imm64;
                if (BE(c)->core.emit_lea_rip) {
                    BE(c)->core.emit_lea_rip(c, phys_dst, rodata_offset);
                }
                break;
            }

            case OP_LEA_LABEL: {
                if (BE(c)->core.emit_lea_label) {
                    size_t patch_pos = BE(c)->core.emit_lea_label(c, phys_dst);
                    if (instr->imm64 != 0) {
                        /* Cross-scope `&&label`: the label's OP_LABEL was
                         * emitted in an ANCESTOR function's pass (already
                         * complete), so its global text offset is in the
                         * persistent user_label_offsets table - patch
                         * directly, exactly like OP_NONLOCAL_GOTO. The
                         * owner is stored 1-based so 0 keeps meaning
                         * "current function". */
                        int owner_fn = (int)instr->imm64 - 1;
                        bool found = false;
                        for (size_t li = 0; li < c->user_label_offset_count; li++) {
                            if (c->user_label_offsets[li].func_idx == (size_t)owner_fn &&
                                c->user_label_offsets[li].ir_label == instr->label_idx) {
                                BE(c)->simd128->patch_jmp(c, patch_pos,
                                                  c->user_label_offsets[li].text_offset);
                                found = true;
                                break;
                            }
                        }
                        if (!found) {
                            diag_report_error_at_token(c, "internal: cross-scope label address not found");
                        }
                    } else if (instr->label_idx < label_count) {
                        size_t label_idx = instr->label_idx;
                        if (label_defined[label_idx]) {
                            BE(c)->simd128->patch_jmp(c, patch_pos, label_offsets[label_idx]);
                        } else {
                            if (label_patch_counts[label_idx] >= label_patch_caps[label_idx]) {
                                size_t new_cap = label_patch_caps[label_idx] ? label_patch_caps[label_idx] * 2 : 4;
                                size_t *new_patches = (size_t *)realloc(label_patches[label_idx], new_cap * sizeof(size_t));
                                if (new_patches) {
                                    label_patches[label_idx] = new_patches;
                                    label_patch_caps[label_idx] = new_cap;
                                }
                            }
                            if (label_patches[label_idx] && label_patch_counts[label_idx] < label_patch_caps[label_idx]) {
                                label_patches[label_idx][label_patch_counts[label_idx]++] = patch_pos;
                            }
                        }
                    }
                }
                break;
            }

            case OP_MOV_GLOBAL: {
                /* Global variable load with relocation */
                const char *symbol_name = (const char *)(intptr_t)instr->imm64;
                if (c->isa == ISA_RISCV64 || c->isa == ISA_RISCV32) {
                    /* RISC-V: auipc dst, 0; addi dst, dst, 0 */
                    int r = phys_dst & 0x1F;
                    uint32_t auipc = (uint32_t)(((uint32_t)r << 7) | 0x17u);
                    uint32_t addi  = (uint32_t)(((uint32_t)r << 15) | ((uint32_t)r << 7) | 0x13u);
                    zero_cc_emit_u32(&c->text_section, auipc);
                    zero_cc_emit_u32(&c->text_section, addi);
                } else if (c->isa == ISA_AARCH64) {
                    /* AArch64: adrp dst, 0; add dst, dst, 0 */
                    int r = phys_dst & 0x1F;
                    uint32_t adrp = 0x90000000u | (uint32_t)r;
                    uint32_t add  = 0x91000000u | ((uint32_t)r << 5) | (uint32_t)r;
                    zero_cc_emit_u32(&c->text_section, adrp);
                    zero_cc_emit_u32(&c->text_section, add);
                } else if (c->isa == ISA_AARCH32) {
                    /* AArch32: movw dst, #0; movt dst, #0 */
                    uint32_t r = (uint32_t)(phys_dst & 0xF);
                    zero_cc_emit_u32(&c->text_section, 0xE3000000u | (r << 12));
                    zero_cc_emit_u32(&c->text_section, 0xE3400000u | (r << 12));
                } else if (BE(c)->core.emit_mov_imm) {
                    BE(c)->core.emit_mov_imm(c, phys_dst, 0);
                }
                /* Store symbol name for relocation patching. x86-64 movabs is
                 * 10 bytes (8-byte reloc field at the end); RISC-V emits an
                 * auipc+addi pair; AArch64 emits an adrp+add pair; AArch32 emits
                 * a movw+movt pair (4-byte reloc field at the end). */
                size_t reloc_field = zc_target_text_sym_reloc_field(c);
                if (c->reloc_count < ZERO_CC_MAX_RELOCS) {
                    ZeroCCReloc *r = &c->relocs[c->reloc_count++];
                    r->text_patch_offset = BE(c)->core.get_code_offset(c) - reloc_field;
                    snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", symbol_name);
                    r->is_call = false;
                } else {
                    zero_cc_reloc_overflow_note(c);
                }
                break;
            }

            case OP_TLS_LEA: {
                /* Address of a _Thread_local static (initial-exec, x86-64
                 * AOT only).  The canonical idiom (the same one GCC emits
                 * for &tlsvar), with both halves in the destination
                 * register so no scratch is needed:
                 *   movq %fs:0, dst            (64 48 8B 04 25 00*4)
                 *   leaq $var@tpoff(dst), dst  (48 8D modrm disp32)
                 * with an R_X86_64_TPOFF32 relocation over the lea's
                 * 32-bit displacement (S + A - G), so the register ends
                 * up holding thread_ptr + (S - G) = the variable address.
                 * JIT mode never reaches here (TLS vars are plain globals
                 * there, lowered as OP_MOV_GLOBAL). */
                const char *symbol_name = (const char *)(intptr_t)instr->imm64;
                if (c->isa != ISA_X86_64) {
                    /* Defensive: the TLS backend rejects non-x86-64 at
                     * declaration time, so this is unreachable in practice. */
                    BE(c)->core.emit_mov_imm(c, phys_dst, 0);
                    break;
                }
                int d = phys_dst & 7;
                int r_bit = (phys_dst >> 3) & 1;
                /* movq %fs:0, dst */
                zero_cc_emit_u8(&c->text_section, 0x64);                 /* FS override */
                zero_cc_emit_u8(&c->text_section, 0x48 | (r_bit << 2));  /* REX.W|R */
                zero_cc_emit_u8(&c->text_section, 0x8B);                 /* mov r64, r/m64 */
                zero_cc_emit_u8(&c->text_section, (d << 3) | 4);         /* mod=00 reg=dst rm=101 */
                zero_cc_emit_u8(&c->text_section, 0x25);                 /* SIB: disp32-only */
                zero_cc_emit_u32(&c->text_section, 0);                   /* disp32 = 0 */
                /* leaq $var@tpoff, dst: mod=10, reg=dst, rm=dst */
                zero_cc_emit_u8(&c->text_section, 0x48 | (r_bit << 2) | r_bit); /* REX.W|R|B */
                zero_cc_emit_u8(&c->text_section, 0x8D);                 /* lea r64, m */
                zero_cc_emit_u8(&c->text_section, 0x80 | (d << 3) | d);  /* mod=10 reg=dst rm=dst */
                if (d == 4) zero_cc_emit_u8(&c->text_section, 0x24);     /* SIB for rsp base */
                zero_cc_emit_u32(&c->text_section, 0);                   /* disp32 <- TPOFF32 */
                if (c->reloc_count < ZERO_CC_MAX_RELOCS) {
                    ZeroCCReloc *r = &c->relocs[c->reloc_count++];
                    r->text_patch_offset = BE(c)->core.get_code_offset(c) - 4;
                    snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", symbol_name);
                    r->is_call = false;
                    r->is_tls = true;
                } else {
                    zero_cc_reloc_overflow_note(c);
                }
                break;
            }

            case OP_JMP_LABEL: {
                /* Unconditional jump to label (for break/continue/goto) */
                BE(c)->core.emit_jmp(c, "");
                /* Store patch info for later resolution */
                /* Note: label resolution is handled separately in emit_return_jumps */
                break;
            }

            case OP_CALL:
                emit_mc_call(c, i, instr, spill_base_offset, &call_idx);
                break;

            case OP_NOT:
                BE(c)->core.emit_not(c, phys_dst, phys_src1);
                break;

            case OP_LNOT:  /* Logical NOT: cmp_zero src; cond_set dst, EQ */
                BE(c)->core.emit_cmp_zero(c, phys_src1);
                if (BE(c)->core.emit_cond_set) {
                    BE(c)->core.emit_cond_set(c, phys_dst, CC_EQ);
                }
                break;

            case OP_LABEL:
                if (instr->label_idx < label_count) {
                    size_t label_idx = instr->label_idx;
                    /* Sprint 99: a nonlocal-goto landing point in a
                     * frame-pointer-omitted function must re-establish the
                     * entry-time FP register (the jump restored the target
                     * anchor, but the OFP epilogue never puts the caller's
                     * value back). The label must point AT the restore
                     * instruction, so record the offset first, then emit.
                     * Local jumps landing here are unaffected: in OFP mode
                     * the FP register already holds the entry value. */
                    bool nl_landing = false;
                    if (c->lowering.omit_frame_pointer && c->lowering.fp_snap_off > 0 &&
                        BE(c)->core.emit_load) {
                        const ZeroCCFunction *lf = &c->functions[c->lowering.current_func_idx];
                        for (int li = 0; li < lf->nl_label_count; li++) {
                            if (lf->nl_label_ir[li] == (uint16_t)label_idx) {
                                nl_landing = true;
                                break;
                            }
                        }
                    }
                    label_defined[label_idx] = true;
                    label_offsets[label_idx] = BE(c)->core.get_code_offset(c);
                    if (nl_landing) {
                        BE(c)->core.emit_load(c, BE(c)->fp_reg, zero_cc_frame_base_reg(c),
                                         zero_cc_frame_disp(c, -c->lowering.fp_snap_off));
                    }
                    for (size_t j = 0; j < label_patch_counts[label_idx]; j++) {
                        BE(c)->simd128->patch_jmp(c, label_patches[label_idx][j], label_offsets[label_idx]);
                    }
                    label_patch_counts[label_idx] = 0;
                    if (c->user_label_offset_count < 256) {
                        c->user_label_offsets[c->user_label_offset_count].func_idx = c->lowering.current_func_idx;
                        c->user_label_offsets[c->user_label_offset_count].ir_label = (uint16_t)label_idx;
                        c->user_label_offsets[c->user_label_offset_count].text_offset = label_offsets[label_idx];
                        c->user_label_offset_count++;
                    }
                }
                break;

            case OP_JMP:
            case OP_JE:
            case OP_JNE:
            case OP_JL:
            case OP_JLE:
            case OP_JG:
            case OP_JCOND: {
                if (instr->op == OP_JMP) {
                    /* Fallthrough optimization: skip jump if next active instruction is target label */
                    size_t next_idx = i + 1;
                    while (next_idx < count && (instrs[next_idx].op == OP_DEAD || instrs[next_idx].op == OP_NOP)) {
                        next_idx++;
                    }
                    if (next_idx < count && instrs[next_idx].op == OP_LABEL && instrs[next_idx].label_idx == instr->label_idx) {
                        break;
                    }
                    /* Option 2: Inline epilogue on early returns when no static-local mirror or CSR reload is required */
                    if (instr->label_idx == c->lowering.epilogue_label &&
                        !c->lowering.has_stack_protector &&
                        c->lowering.static_local_rt_off == 0 &&
                        c->regalloc.used_callee_saved_gpr_mask == 0 &&
                        BE(c)->core.emit_leave && BE(c)->core.emit_ret) {
                        BE(c)->core.emit_leave(c);
                        BE(c)->core.emit_ret(c);
                        break;
                    }
                }
                size_t patch_pos = 0;
                switch (instr->op) {
                    case OP_JMP: patch_pos = BE(c)->core.emit_jmp(c, ""); break;
                    case OP_JE:
                        BE(c)->core.emit_test(c, phys_src1, phys_src1);
                        patch_pos = BE(c)->core.emit_jeq(c, "");
                        break;
                    case OP_JNE:
                        BE(c)->core.emit_test(c, phys_src1, phys_src1);
                        patch_pos = BE(c)->core.emit_jne(c, "");
                        break;
                    case OP_JL:  patch_pos = BE(c)->core.emit_jlt(c, ""); break;
                    case OP_JLE: patch_pos = BE(c)->core.emit_jle(c, ""); break;
                    case OP_JG:  patch_pos = BE(c)->core.emit_jgt(c, ""); break;
                    case OP_JCOND:
                        patch_pos = BE(c)->core.emit_jcond(c, (int)instr->temp_src1, "");
                        break;
                    default: break;
                }
                if (instr->label_idx < label_count) {
                    size_t label_idx = instr->label_idx;
                    if (label_defined[label_idx]) {
                        BE(c)->simd128->patch_jmp(c, patch_pos, label_offsets[label_idx]);
                    } else {
                        if (label_patch_counts[label_idx] >= label_patch_caps[label_idx]) {
                            size_t new_cap = label_patch_caps[label_idx] ? label_patch_caps[label_idx] * 2 : 4;
                            size_t *new_patches = (size_t *)realloc(label_patches[label_idx], new_cap * sizeof(size_t));
                            if (new_patches) {
                                label_patches[label_idx] = new_patches;
                                label_patch_caps[label_idx] = new_cap;
                            }
                        }
                        if (label_patches[label_idx] && label_patch_counts[label_idx] < label_patch_caps[label_idx]) {
                            label_patches[label_idx][label_patch_counts[label_idx]++] = patch_pos;
                        }
                    }
                }
                break;
            }

            case OP_CALL_INDIRECT:
                /* Call through register pointer */
                if (BE(c)->core.emit_call_reg) {
                    BE(c)->core.emit_call_reg(c, phys_src1);
                }
                break;

            case OP_JMP_INDIRECT:
                /* Jump through register pointer */
                if (BE(c)->core.emit_jmp_reg) {
                    BE(c)->core.emit_jmp_reg(c, phys_src1);
                }
                break;

            case OP_SETJMP: {
                int s2 = BE(c)->scratch_reg2;
                int ret_reg = BE(c)->core.get_int_reg ? BE(c)->core.get_int_reg(VREG_0) : 0;
                int32_t w = zc_target_slot_size(c);
                /* buf[0] = FP, buf[2] = SP (via s2 for AArch64 SP encoding),
                 * buf[1] = .Lsetjmp_resume PC, VREG_0 = 0, then .Lsetjmp_resume: */
                BE(c)->core.emit_store(c, BE(c)->fp_reg, phys_src1, 0);
                BE(c)->core.emit_mov_reg(c, s2, BE(c)->sp_reg);
                BE(c)->core.emit_store(c, s2, phys_src1, 2 * w);
                size_t patch_pos = BE(c)->core.emit_lea_label(c, s2);
                BE(c)->core.emit_store(c, s2, phys_src1, 1 * w);
                BE(c)->core.emit_mov_imm(c, ret_reg, 0);
                BE(c)->simd128->patch_jmp(c, patch_pos, BE(c)->core.get_code_offset(c));
                break;
            }

            case OP_LONGJMP: {
                int s1 = BE(c)->scratch_reg1;
                int s2 = BE(c)->scratch_reg2;
                int ret_reg = BE(c)->core.get_int_reg ? BE(c)->core.get_int_reg(VREG_0) : 0;
                int32_t w = zc_target_slot_size(c);
                /* s1 = buf (never aliases phys_src2), VREG_0 = val,
                 * FP = buf[0], SP = buf[2], jmp *buf[1] */
                BE(c)->core.emit_mov_reg(c, s1, phys_src1);
                BE(c)->core.emit_mov_reg(c, ret_reg, phys_src2);
                BE(c)->core.emit_load(c, BE(c)->fp_reg, s1, 0);
                BE(c)->core.emit_load(c, s2, s1, 2 * w);
                BE(c)->core.emit_mov_reg(c, BE(c)->sp_reg, s2);
                BE(c)->core.emit_load(c, s2, s1, 1 * w);
                BE(c)->core.emit_jmp_reg(c, s2);
                break;
            }

            case OP_NONLOCAL_GOTO: {
                /* Sprint 99: restore the label's scope (rbp, rsp) from the
                 * hidden pair params, then jump to the ancestor label.
                 * The ancestor was compiled first, so its label text
                 * offsets are already in user_label_offsets. */
                int target_fn = (int)instr->imm64;
                size_t target_off = 0;
                bool found = false;
                for (size_t li = 0; li < c->user_label_offset_count; li++) {
                    if (c->user_label_offsets[li].func_idx == (size_t)target_fn &&
                        c->user_label_offsets[li].ir_label == instr->label_idx) {
                        target_off = c->user_label_offsets[li].text_offset;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    diag_report_error_at_token(c, "internal: nonlocal goto target label not found");
                    break;
                }
                BE(c)->core.emit_mov_reg(c, BE(c)->fp_reg, phys_src1);
                BE(c)->core.emit_mov_reg(c, BE(c)->sp_reg, phys_src2);
                if (c->isa == ISA_X86_64) {
                    size_t patch_pos = BE(c)->core.emit_jmp(c, "");
                    BE(c)->simd128->patch_jmp(c, patch_pos, target_off);
                } else if (c->isa == ISA_AARCH64) {
                    zero_cc_aarch64_emit_nonlocal_goto_jump(c, target_off);
                } else if (c->isa == ISA_RISCV64) {
                    zero_cc_riscv_emit_nonlocal_goto_jump(c, target_off);
                } else {
                    diag_report_error_at_token(c,
                        "nonlocal goto is not supported on this target "
                        "(RISC-V32 has no trampoline / pair plumbing)");
                }
                break;
            }

            case OP_PUSH:
                /* Push register to stack */
                if (BE(c)->core.emit_push_reg) {
                    BE(c)->core.emit_push_reg(c, phys_src1);
                }
                break;

            case OP_POP:
                /* Pop register from stack */
                if (BE(c)->core.emit_pop_reg) {
                    BE(c)->core.emit_pop_reg(c, phys_dst);
                }
                break;

            case OP_ADD_IMM:
                /* Add immediate to register */
                if (BE(c)->core.emit_add_imm) {
                    BE(c)->core.emit_add_imm(c, phys_dst, (int16_t)instr->imm);
                }
                break;

            case OP_SUB_IMM:
                /* Subtract immediate from register */
                if (BE(c)->core.emit_sub_imm) {
                    BE(c)->core.emit_sub_imm(c, phys_dst, (int16_t)instr->imm);
                }
                break;

            case OP_INC:
                /* Increment register */
                if (BE(c)->core.emit_inc) {
                    BE(c)->core.emit_inc(c, phys_dst);
                }
                break;

            case OP_DEC:
                /* Decrement register */
                if (BE(c)->core.emit_dec) {
                    BE(c)->core.emit_dec(c, phys_dst);
                }
                break;

            case OP_SAR:
                /* Arithmetic shift right */
                if (BE(c)->core.emit_sar) {
                    BE(c)->core.emit_sar(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            case OP_RET:
                /* Return from function - already handled by emit_leave/emit_ret after loop */
                break;

            case OP_EPILOGUE:
                /* Function epilogue - already handled by emit_leave/emit_ret after loop */
                break;

            case OP_STACK_ALIGN:
                /* Align stack pointer */
                if (BE(c)->core.emit_stack_align) {
                    BE(c)->core.emit_stack_align(c, (uint8_t)instr->imm);
                }
                break;

            default:
                break;
        }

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
                BE(c)->core.emit_store(c, BE(c)->scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off));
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


