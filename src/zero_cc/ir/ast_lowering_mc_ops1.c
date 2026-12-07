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
#include "zero_cc/ir/ast_lowering_mc_internal.h"

/* Sprint 372: opcode groups split out of emit_ir_to_machine_code. */

int mc_emit_chunk0(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    int spill_dst = m->spill_dst;
    int g64_dhi = m->g64_dhi;
    int g64_s1hi = m->g64_s1hi;
    int g64_s2hi = m->g64_s2hi;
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
            default:
                return 0;
        }
    m->phys_dst = phys_dst;
    m->phys_src1 = phys_src1;
    m->phys_src2 = phys_src2;
    m->spill_dst = spill_dst;
    m->g64_dhi = g64_dhi;
    m->g64_s1hi = g64_s1hi;
    m->g64_s2hi = g64_s2hi;
    return 1;
}

int mc_emit_chunk1(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    int g128_dhi = m->g128_dhi;
    int g128_s1hi = m->g128_s1hi;
    int g128_s2hi = m->g128_s2hi;
    int g64_dhi = m->g64_dhi;
    int g64_s1hi = m->g64_s1hi;
    int g64_s2hi = m->g64_s2hi;
    switch (instr->op) {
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

            default:
                return 0;
        }
    m->phys_dst = phys_dst;
    m->phys_src1 = phys_src1;
    m->phys_src2 = phys_src2;
    m->g128_dhi = g128_dhi;
    m->g128_s1hi = g128_s1hi;
    m->g128_s2hi = g128_s2hi;
    m->g64_dhi = g64_dhi;
    m->g64_s1hi = g64_s1hi;
    m->g64_s2hi = g64_s2hi;
    return 1;
}

int mc_emit_chunk2(ZeroCCCompiler *c, MCEmitCtx *m) {
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    size_t i = m->i;
    switch (instr->op) {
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

            default:
                return 0;
        }
    m->phys_dst = phys_dst;
    m->phys_src1 = phys_src1;
    m->phys_src2 = phys_src2;
    return 1;
}
