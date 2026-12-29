#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/sve_pred_emit.h"
#include "zero_cc/dwarf/dwarf.h"
#include "zero_cc/isa/aarch64/aarch64_internal.h"
#include "zero_cc/isa/aarch32/aarch32_internal.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/isa/isa_backend_avx512.h"
#include "zero_cc/isa/isa_backend_int128.h"
#include "zero_cc/isa/isa_backend_rvv.h"
#include "zero_cc/isa/isa_backend_simd128.h"
#include "zero_cc/isa/isa_backend_simd256.h"
#include "zero_cc/isa/isa_backend_sve.h"
#include "zero_cc/ir/lowering/x86_fib_stage.h"
#include "zero_cc/ir/lowering/x86_scan_byte.h"
#include "zero_cc/ir/lowering/mc/internal.h"

/* Sprint 372: opcode groups split out of emit_ir_to_machine_code. */

/* Sprint 377: integer arithmetic, moves, loads and stores, address ops, overflow and sanitizer checks. */

int zc_mc_emit_scalar(ZeroCCCompiler *c, MCEmitCtx *m) {
    size_t label_count = m->label_count;
    bool *label_defined = m->label_defined;
    size_t *label_offsets = m->label_offsets;
    size_t **label_patches = m->label_patches;
    size_t *label_patch_counts = m->label_patch_counts;
    size_t *label_patch_caps = m->label_patch_caps;
    const Instr *instr = m->instr;
    int phys_dst = m->phys_dst;
    int phys_src1 = m->phys_src1;
    int phys_src2 = m->phys_src2;
    int spill_dst = m->spill_dst;
    int g128_dhi = m->g128_dhi;
    int g128_s1hi = m->g128_s1hi;
    int g128_s2hi = m->g128_s2hi;
    int g64_dhi = m->g64_dhi;
    int g64_s1hi = m->g64_s1hi;
    int g64_s2hi = m->g64_s2hi;
    if (x86_fib_emit_counter32(c, instr, phys_src1, NULL)) return 1;
    if (x86_scan_load_byte(c, instr, phys_dst, phys_src1, NULL)) return 1;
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
                if (c->tgt.isa == ISA_X86_64 && instr->imm == X86_COPY_LOW32) {
                    x86_emit_copy_low32(c, phys_dst, 0, false);
                    break;
                }
                if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm) {
                    BE(c)->core.emit_alu_imm(c, instr->op, phys_dst, phys_src1, instr->imm64);
                    break;
                }
                BE(c)->core.emit_add(c, phys_dst, phys_src1, phys_src2);
                break;

            case OP_SUB:
                if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm) {
                    BE(c)->core.emit_alu_imm(c, instr->op, phys_dst, phys_src1, instr->imm64);
                    break;
                }
                BE(c)->core.emit_sub(c, phys_dst, phys_src1, phys_src2);
                break;

            /* zero_san v1 (x86-64): signed-integer-overflow trap after signed
             * add/sub/mul. The preceding op set the CPU flags; we check whether
             * the raw 64-bit result fits in `width` signed bits and trap (ud2)
             * if not. All inline, no labels/fixups needed. */
            case OP_OVF_TRAP: {
                if (c->tgt.isa != ISA_X86_64) {
                    /* Sprint 163: compare-based check on aarch64/riscv.
                     * The operands (a, b) + op are carried in temp_src1/
                     * temp_src2 + imm; the shared loop has already resolved
                     * them to phys_src1/phys_src2 (with spill reloads), so
                     * they are valid here. */
                    int width = zc_ovf_trap_width(c, instr);
                    int op = (int)instr->imm;
                    if (c->tgt.isa == ISA_RISCV32 && width == 8) {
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
                if (c->tgt.isa == ISA_X86_64) {
                    uint8_t rex_mov = 0x49 | ((phys >= 8) ? 0x04 : 0);
                    /* mov %phys, %r11 */
                    me_emit_u8(c, rex_mov);
                    me_emit_u8(c, 0x89);
                    me_emit_u8(c, 0xC0 | ((phys & 7) << 3) | 3);
                    /* shrq $3, %r11 */
                    me_emit_u8(c, 0x49); me_emit_u8(c, 0xC1); me_emit_u8(c, 0xEB); me_emit_u8(c, 0x03);
                    /* movabsq $&__asan_shadow_offset, %r10 */
                    me_emit_u8(c, 0x49); me_emit_u8(c, 0xBA);
                    if (c->jit.mode) {
                        extern uintptr_t __asan_shadow_offset;
                        uintptr_t s_off_addr = (uintptr_t)&__asan_shadow_offset;
                        zero_cc_emit_u64(&c->out.text_section, s_off_addr);
                    } else {
                        zero_cc_emit_u64(&c->out.text_section, 0);
                        if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
                            ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
                            r->text_patch_offset = c->out.text_section.length - 8;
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
                    size_t jz_patch = c->out.text_section.length;
                    me_emit_u8(c, 0x74); me_emit_u8(c, 0x00);
                    /* cmpq $7, %r10 */
                    me_emit_u8(c, 0x49); me_emit_u8(c, 0x83); me_emit_u8(c, 0xFA); me_emit_u8(c, 0x07);
                    /* ja .fail */
                    size_t ja_patch = c->out.text_section.length;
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
                    size_t jbe_patch = c->out.text_section.length;
                    me_emit_u8(c, 0x76); me_emit_u8(c, 0x00);

                    /* .fail: call __asan_report_error(addr, size, is_write, poison) */
                    size_t fail_loc = c->out.text_section.length;
                    c->out.text_section.data[ja_patch + 1] = (uint8_t)(fail_loc - (ja_patch + 2));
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
                    size_t ok_loc = c->out.text_section.length;
                    c->out.text_section.data[jz_patch + 1] = (uint8_t)(ok_loc - (jz_patch + 2));
                    c->out.text_section.data[jbe_patch + 1] = (uint8_t)(ok_loc - (jbe_patch + 2));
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
                if (c->tgt.isa == ISA_X86_64 && instr->imm == X86_COPY_LOW32)
                    x86_emit_copy_low32(c, phys_dst, phys_src2, true);
                else BE(c)->core.emit_mul(c, phys_dst, phys_src1, phys_src2);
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
                if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm) {
                    BE(c)->core.emit_alu_imm(c, instr->op, phys_dst, phys_src1, instr->imm64);
                    break;
                }
                BE(c)->core.emit_and(c, phys_dst, phys_src1, phys_src2);
                break;

            case OP_OR:
                if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm) {
                    BE(c)->core.emit_alu_imm(c, instr->op, phys_dst, phys_src1, instr->imm64);
                    break;
                }
                BE(c)->core.emit_or(c, phys_dst, phys_src1, phys_src2);
                break;

            case OP_XOR:
                if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm) {
                    BE(c)->core.emit_alu_imm(c, instr->op, phys_dst, phys_src1, instr->imm64);
                    break;
                }
                BE(c)->core.emit_xor(c, phys_dst, phys_src1, phys_src2);
                break;

            /* GNU __int128 (Sprint 109): 128-bit ops on a (lo,hi) GPR128 pair.
             * phys_dst/phys_src1/phys_src2 are the low halves and g128_dhi/g128_s1hi/
             * g128_s2hi are the high halves, both spill-aware (a spilled GPR128 temp
             * is reloaded into a reserved scratch pair; see the block above). */
                return 0;
            case OP_TRUNC64_32:
                if ((BE(c)->int128 && BE(c)->int128->emit_trunc64_32))
                    BE(c)->int128->emit_trunc64_32(c, phys_dst, phys_src1, g64_s1hi);
                break;
            case OP_MOV64_IMM:
                if ((BE(c)->int128 && BE(c)->int128->emit_mov64_imm))
                    BE(c)->int128->emit_mov64_imm(c, phys_dst, g64_dhi, instr->imm64);
                break;

            case OP_SHL:
                if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm) {
                    BE(c)->core.emit_alu_imm(c, instr->op, phys_dst, phys_src1, instr->imm64);
                    break;
                }
                BE(c)->core.emit_shl(c, phys_dst, phys_src1, phys_src2);
                break;

            case OP_SHR:
                if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm) {
                    BE(c)->core.emit_alu_imm(c, instr->op, phys_dst, phys_src1, instr->imm64);
                    break;
                }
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
                c->lowering.cmp_is_64 = 0;  /* Sprint 765: a plain compare
                                             * supersedes any earlier
                                             * OP_CMP64 flag state (the
                                             * text emitter already cleared
                                             * it; raw riscv32/aarch32
                                             * cond_set otherwise reused
                                             * stale 64-bit operands). */
                if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_cmp_imm) {
                    /* Sprint 492: immediate-form compare (folded MOV_IMM). */
                    c->lowering.cmp_src2 = -1;
                    BE(c)->core.emit_cmp_imm(c, phys_src1, instr->imm64);
                } else if (cmp_fp && BE(c)->core.emit_fp_cmp) {
                    BE(c)->core.emit_fp_cmp(c, phys_src1, phys_src2);
                } else {
                    BE(c)->core.emit_cmp(c, phys_src1, phys_src2);
                }
                break;
            }

            case OP_X86_ROL64_IMM:
                x86_emit_rol64_imm(c, phys_dst, phys_src1, (uint16_t)instr->imm);
                break;

            case OP_X86_STMXCSR:
                x86_emit_stmxcsr(c, phys_src1);
                break;

            case OP_X86_DUP_F64:
                x86_emit_dup_f64(c, phys_dst, phys_src1);
                break;

            case OP_AARCH64_LOOP_IDIOM:
                aarch64_emit_loop_idiom(c, phys_src1, instr->temp_src2 == TEMP_NONE ? -1 : phys_src2,
                                       instr->imm64, instr->imm);
                break;

            case OP_AARCH64_READ_FPCR:
                if (c->asm_st.emit) aarch64_emit_read_fpcr_asm(c, phys_dst, c->asm_st.out);
                else aarch64_emit_read_fpcr(c, phys_dst);
                break;

            case OP_AARCH64_LD1_F64X2:
                if (c->asm_st.emit) aarch64_emit_ld1_f64x2_asm(c, phys_dst, phys_src1, instr->imm != 0, c->asm_st.out);
                else aarch64_emit_ld1_f64x2(c, phys_dst, phys_src1, instr->imm != 0);
                break;

            case OP_AARCH64_ST1_F64X2:
                if (c->asm_st.emit) aarch64_emit_st1_f64x2_asm(c, phys_src2, phys_src1, c->asm_st.out);
                else aarch64_emit_st1_f64x2(c, phys_src2, phys_src1);
                break;

            case OP_X86_CMOV_GT:
                x86_emit_cmov_gt(c, phys_dst, phys_src1, phys_src2);
                break;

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

            case OP_LOAD_16:
                if (BE(c)->core.emit_load_16) {
                    BE(c)->core.emit_load_16(c, phys_dst, phys_src1);
                }
                break;

            case OP_LOAD_32:
                if (c->tgt.isa == ISA_X86_64 && instr->imm) {
                    x86_emit_movl_indexed(c, phys_dst, phys_src1, instr->imm - 1, false);
                } else if (BE(c)->core.emit_load_32) {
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
                if (c->tgt.isa == ISA_X86_64 && instr->imm) {
                    x86_emit_movl_indexed(c, phys_src1, phys_src2, instr->imm - 1, true);
                } else if (BE(c)->core.emit_store_32) {
                    BE(c)->core.emit_store_32(c, phys_src1, phys_src2);
                }
                break;

            case OP_VLA_ALLOC:
                c->lowering.vla.cur_sp_slot_disp = instr->imm;
                if (BE(c)->core.emit_vla_alloc) {
                    BE(c)->core.emit_vla_alloc(c, phys_dst, phys_src1);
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
                if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                    /* RISC-V: auipc dst, 0; addi dst, dst, 0 */
                    int r = phys_dst & 0x1F;
                    uint32_t auipc = (uint32_t)(((uint32_t)r << 7) | 0x17u);
                    uint32_t addi  = (uint32_t)(((uint32_t)r << 15) | ((uint32_t)r << 7) | 0x13u);
                    zero_cc_emit_u32(&c->out.text_section, auipc);
                    zero_cc_emit_u32(&c->out.text_section, addi);
                } else if (c->tgt.isa == ISA_AARCH64) {
                    /* AArch64: adrp dst, 0; add dst, dst, 0 */
                    int r = phys_dst & 0x1F;
                    uint32_t adrp = 0x90000000u | (uint32_t)r;
                    uint32_t add  = 0x91000000u | ((uint32_t)r << 5) | (uint32_t)r;
                    zero_cc_emit_u32(&c->out.text_section, adrp);
                    zero_cc_emit_u32(&c->out.text_section, add);
                } else if (c->tgt.isa == ISA_AARCH32) {
                    /* AArch32: movw dst, #0; movt dst, #0 */
                    uint32_t r = (uint32_t)(phys_dst & 0xF);
                    arm32_emit_u32(c, 0xE3000000u | (r << 12));
                    arm32_emit_u32(c, 0xE3400000u | (r << 12));
                } else if (BE(c)->core.emit_mov_imm) {
                    BE(c)->core.emit_mov_imm(c, phys_dst, 0);
                }
                /* Store symbol name for relocation patching. x86-64 movabs is
                 * 10 bytes (8-byte reloc field at the end); RISC-V emits an
                 * auipc+addi pair; AArch64 emits an adrp+add pair; AArch32 emits
                 * a movw+movt pair (4-byte reloc field at the end). */
                size_t reloc_field = zc_target_text_sym_reloc_field(c);
                if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
                    ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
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
                if (c->tgt.isa != ISA_X86_64) {
                    /* Defensive: the TLS backend rejects non-x86-64 at
                     * declaration time, so this is unreachable in practice. */
                    BE(c)->core.emit_mov_imm(c, phys_dst, 0);
                    break;
                }
                int d = phys_dst & 7;
                int r_bit = (phys_dst >> 3) & 1;
                /* movq %fs:0, dst */
                zero_cc_emit_u8(&c->out.text_section, 0x64);                 /* FS override */
                zero_cc_emit_u8(&c->out.text_section, 0x48 | (r_bit << 2));  /* REX.W|R */
                zero_cc_emit_u8(&c->out.text_section, 0x8B);                 /* mov r64, r/m64 */
                zero_cc_emit_u8(&c->out.text_section, (d << 3) | 4);         /* mod=00 reg=dst rm=101 */
                zero_cc_emit_u8(&c->out.text_section, 0x25);                 /* SIB: disp32-only */
                zero_cc_emit_u32(&c->out.text_section, 0);                   /* disp32 = 0 */
                /* leaq $var@tpoff, dst: mod=10, reg=dst, rm=dst */
                zero_cc_emit_u8(&c->out.text_section, 0x48 | (r_bit << 2) | r_bit); /* REX.W|R|B */
                zero_cc_emit_u8(&c->out.text_section, 0x8D);                 /* lea r64, m */
                zero_cc_emit_u8(&c->out.text_section, 0x80 | (d << 3) | d);  /* mod=10 reg=dst rm=dst */
                if (d == 4) zero_cc_emit_u8(&c->out.text_section, 0x24);     /* SIB for rsp base */
                zero_cc_emit_u32(&c->out.text_section, 0);                   /* disp32 <- TPOFF32 */
                if (c->out.reloc_count < ZERO_CC_MAX_RELOCS) {
                    ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
                    r->text_patch_offset = BE(c)->core.get_code_offset(c) - 4;
                    snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", symbol_name);
                    r->is_call = false;
                    r->is_tls = true;
                } else {
                    zero_cc_reloc_overflow_note(c);
                }
                break;
            }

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

            case OP_SAR:
                /* Arithmetic shift right */
                if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm) {
                    BE(c)->core.emit_alu_imm(c, instr->op, phys_dst, phys_src1, instr->imm64);
                    break;
                }
                if (BE(c)->core.emit_sar) {
                    BE(c)->core.emit_sar(c, phys_dst, phys_src1, phys_src2);
                }
                break;

            default:
                return 0;
        }
    m->phys_dst = phys_dst;
    m->phys_src1 = phys_src1;
    m->phys_src2 = phys_src2;
    m->spill_dst = spill_dst;
    m->g128_dhi = g128_dhi;
    m->g128_s1hi = g128_s1hi;
    m->g128_s2hi = g128_s2hi;
    m->g64_dhi = g64_dhi;
    m->g64_s1hi = g64_s1hi;
    m->g64_s2hi = g64_s2hi;
    return 1;
}
