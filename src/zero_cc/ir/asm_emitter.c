/* IR-to-assembly dispatch, mostly through backend emitters. */

#include "zero_cc/ir/asm_emitter.h"
#include <stdio.h>
#include <string.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/ir/lowering/lp64_field_disp.h"
#include "zero_cc/ir/lowering/adjacent_spill.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/ir/sve_pred_emit.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/isa_backend_sve.h"
#include "zero_cc/isa/isa_backend_simd256.h"
#include "zero_cc/isa/isa_backend_simd128.h"
#include "zero_cc/isa/isa_backend_rvv.h"
#include "zero_cc/isa/isa_backend_int128.h"
#include "zero_cc/isa/isa_backend_avx512.h"
#include "zero_cc/isa/aarch64/aarch64_internal.h"
#include "zero_cc/ir/lowering/x86_fib_stage.h"
#include "zero_cc/ir/lowering/x86_scan_byte.h"
#include "zero_cc/isa/x86/x86_64_common.h"
/* Get physical register for a temporary */
static inline int asm_get_phys_reg(RegAllocator *ra, int temp) {
    return regalloc_get_reg_for_temp(ra, temp);
}
/* zero_san -fsanitize-trap (Sprint 167): the report block on the x86-64
 * trap path - the checked value (in `reg`), the op code and the check
 * width go into the ABI arg registers (%rdi/%rsi/%rdx), then
 * `call __zerocsan_report`. The caller emits the ud2 (and the skip label)
 * after it: the label spans the block automatically, and the per-ISA trap
 * signal is kept. The value move comes first: `reg` may be %rdi/%rsi/%rdx
 * itself, which the immediate moves below write. The block sits past the
 * skip branch, so the fast path is byte-identical to the no-report
 * codegen. */
static void x86asm_emit_san_report_block(ZeroCCCompiler *c, const char *reg,
                                         int width, int op, FILE *out) {
    (void)c;
    if (strcmp(reg, "rdx") != 0) {
        fprintf(out, "\tmovq\t%%%s,%%rdx\n", reg);
    }
    /* 32-bit immediate moves zero-extend into the 64-bit register - a
     * byte move (`mov $n,%dil`) would leave bits 8-31 stale and the
     * report's %u/%d reads would see garbage. */
    fprintf(out, "\tmov\t$%d,%%edi\n", op);
    fprintf(out, "\tmov\t$%d,%%esi\n", width);
    fprintf(out, "\tcall\t__zerocsan_report\n");
}

/* Emit function label (.globl and func:) */
void emit_function_label_asm(ZeroCCCompiler *c) {
    FILE *out = c->asm_st.out ? c->asm_st.out : stdout;
    size_t func_idx = c->lowering.current_func_idx;

    /* Emit .globl and label (skip .globl for static functions) */
    if (func_idx < c->syms.function_count && c->syms.functions[func_idx].name[0]) {
        if (c->syms.functions[func_idx].section[0]) {
            fprintf(out, "\t.section\t%s,\"ax\",@progbits\n", c->syms.functions[func_idx].section);
        } else if (c->opts.function_sections) {
            fprintf(out, "\t.section\t.text.%s,\"ax\",@progbits\n", zero_cc_fn_emit_symbol(&c->syms.functions[func_idx]));
        }
        if (c->dwarf.enabled) {
            if (func_idx == 0 && c->lex.source_filename) {
                fprintf(out, "\t.file 1 \"%s\"\n", c->lex.source_filename);
            }
            if (c->syms.functions[func_idx].line > 0) {
                fprintf(out, "\t.loc 1 %u %u\n", (unsigned)c->syms.functions[func_idx].line, (unsigned)c->syms.functions[func_idx].col);
            }
        }
        /* Definition label is the emission symbol: nested functions are
         * defined under their mangled __zf<idx>_<name> (calls already
         * target it) and __asm-labeled functions under their label;
         * printing the plain name left both undefined in the -S twin
         * (Sprint 569). */
        if (!c->syms.functions[func_idx].is_static) {
            fprintf(out, "\t.globl %s\n", zero_cc_fn_emit_symbol(&c->syms.functions[func_idx]));
        }
        if (c->tgt.isa == ISA_AARCH32 && c->tgt.is_thumb) {
            fprintf(out, "\t.thumb_func\n");
        }
        fprintf(out, "%s:\n", zero_cc_fn_emit_symbol(&c->syms.functions[func_idx]));
        fflush(out);
    }
}

/* Emit function prologue directly (without IR instruction) */
void emit_prologue_asm(ZeroCCCompiler *c, size_t frame_size) {
    if (BE(c)->core.emit_prologue_asm) {
        BE(c)->core.emit_prologue_asm(c, frame_size);
    }
    if (c->lowering.has_stack_protector && BE(c)->core.emit_stack_guard_init_asm) {
        FILE *out = c->asm_st.out ? c->asm_st.out : stdout;
        BE(c)->core.emit_stack_guard_init_asm(c, c->lowering.canary_stack_off, out);
    }
}

static void emit_load_sized_asm(ZeroCCCompiler *c, int phys_dst, int phys_addr, int size_bytes, FILE *out) {
    if (BE(c)->core.emit_load_sized_asm) {
        BE(c)->core.emit_load_sized_asm(c, phys_dst, phys_addr, size_bytes, out);
    }
}

static void emit_store_sized_asm(ZeroCCCompiler *c, int phys_val, int phys_addr, int size_bytes, FILE *out) {
    if (BE(c)->core.emit_store_sized_asm) {
        BE(c)->core.emit_store_sized_asm(c, phys_val, phys_addr, size_bytes, out);
    }
}

static void emit_test_zero_asm(ZeroCCCompiler *c, int phys_reg, FILE *out) {
    if (BE(c)->core.emit_test_zero_asm) BE(c)->core.emit_test_zero_asm(c, phys_reg, out);
}

static void emit_cmp_regs_asm(ZeroCCCompiler *c, int phys_reg1, int phys_reg2, FILE *out) {
    if (BE(c)->core.emit_cmp_regs_asm) {
        BE(c)->core.emit_cmp_regs_asm(c, phys_reg1, phys_reg2, out);
    }
}

static void asm_emit_instruction_core(ZeroCCCompiler *c, const Instr *instr, size_t idx, size_t func_idx,
                                      int phys_dst, int phys_src1, int phys_src2,
                                      int g128_dhi, int g128_s1hi, int g128_s2hi,
                                      int g64_dhi, int g64_s1hi, int g64_s2hi, FILE *out) {
    if (zc_lp64_emit_field(c, instr, phys_dst, phys_src1, phys_src2, out)) return;
    if (instr->op == OP_SUB && x86_fib_emit_counter32(c, instr, phys_src1, out)) return;
    if (x86_scan_load_byte(c, instr, phys_dst, phys_src1, out)) return;
    if (c->tgt.isa == ISA_X86_64 && instr->imm == X86_COPY_LOW32 &&
        (instr->op == OP_MUL || instr->op == OP_ADD))
        return x86_emit_copy_low32_asm(phys_dst, phys_src2, instr->op == OP_MUL, out);
    switch (instr->op) {
        case OP_TRAP:
            if (BE(c)->core.emit_trap_asm) {
                BE(c)->core.emit_trap_asm(c, out);
            }
            return;

        case OP_SEMIHOSTING:
            if (BE(c)->core.emit_semihosting_asm) {
                BE(c)->core.emit_semihosting_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_MOV_IMM:
            if (BE(c)->core.emit_mov_imm_asm) {
                BE(c)->core.emit_mov_imm_asm(c, phys_dst, instr->imm64, out);
            }
            return;

        case OP_MOV_REG:
            /* Peephole: eliminate redundant register self-moves (mov reg, reg) */
            if (phys_dst == phys_src1) {
                return;
            }
            if (BE(c)->core.emit_mov_reg_asm) {
                BE(c)->core.emit_mov_reg_asm(c, phys_dst, phys_src1, out);
            }
            return;

        case OP_MOV:  /* Load from stack */
            if (BE(c)->core.emit_load_asm) {
                BE(c)->core.emit_load_asm(c, phys_dst, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, (int32_t)instr->imm64), out);
            }
            return;

        case OP_MOV_MEM:  /* Store to stack */
            if (BE(c)->core.emit_store_asm) {
                BE(c)->core.emit_store_asm(c, phys_src1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, (int32_t)instr->imm64), out);
            }
            return;

        case OP_LEA:
            if (BE(c)->core.emit_lea_asm) {
                BE(c)->core.emit_lea_asm(c, phys_dst, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, (int32_t)instr->imm64), out);
            }
            return;

        case OP_DEREF:
            if (BE(c)->core.emit_deref_asm) {
                BE(c)->core.emit_deref_asm(c, phys_dst, phys_src1, out);
            }
            return;

        case OP_LOAD_32:
            if (c->tgt.isa == ISA_X86_64 && instr->imm) x86_emit_movl_indexed_asm(c, phys_dst, phys_src1, instr->imm - 1, false, out); else emit_load_sized_asm(c, phys_dst, phys_src1, 4, out);
            return;

        case OP_LOAD_16:
            emit_load_sized_asm(c, phys_dst, phys_src1, 2, out);
            return;

        case OP_LOAD_BYTE:
            emit_load_sized_asm(c, phys_dst, phys_src1, 1, out);
            return;

        case OP_STORE_64:
            emit_store_sized_asm(c, phys_src1, phys_src2, 8, out);
            return;

        case OP_STORE_32:
            if (c->tgt.isa == ISA_X86_64 && instr->imm) x86_emit_movl_indexed_asm(c, phys_src1, phys_src2, instr->imm - 1, true, out); else emit_store_sized_asm(c, phys_src1, phys_src2, 4, out);
            return;

        case OP_STORE_16:
            emit_store_sized_asm(c, phys_src1, phys_src2, 2, out);
            return;

        case OP_STORE_BYTE:
            emit_store_sized_asm(c, phys_src1, phys_src2, 1, out);
            return;

        case OP_ADD:
            if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm_asm) {
                BE(c)->core.emit_alu_imm_asm(c, instr->op, phys_dst, phys_src1, instr->imm64, out);
                return;
            }
            if (BE(c)->core.emit_add_asm) {
                BE(c)->core.emit_add_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_SUB:
            if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm_asm) {
                BE(c)->core.emit_alu_imm_asm(c, instr->op, phys_dst, phys_src1, instr->imm64, out);
                return;
            }
            if (BE(c)->core.emit_sub_asm) {
                BE(c)->core.emit_sub_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        /* zero_san v1 (x86-64): signed-integer-overflow trap after signed
         * add/sub/mul. The preceding op set the CPU flags; we check whether
         * the raw 64-bit result fits in `width` signed bits and emit ud2
         * if not. All inline, self-contained labels. */
        case OP_OVF_TRAP: {
            if (c->tgt.isa != ISA_X86_64) {
                /* Sprint 163: compare-based check on aarch64/riscv. Operands
                 * (a, b) + op are carried in temp_src1/temp_src2 + imm (already
                 * resolved to phys_src1/phys_src2 by the caller). */
                int width = zc_ovf_trap_width(c, instr);
                int op = (int)instr->imm;
                if (c->tgt.isa == ISA_RISCV32 && width == 8) {
                    if ((BE(c)->int128 && BE(c)->int128->emit_ovf_trap64_asm)) {
                        BE(c)->int128->emit_ovf_trap64_asm(c, phys_dst, g64_dhi,
                                                      phys_src1, g64_s1hi,
                                                      phys_src2, g64_s2hi,
                                                      width, op, out);
                    }
                } else if (BE(c)->core.emit_ovf_trap_asm) {
                    BE(c)->core.emit_ovf_trap_asm(c, phys_dst, phys_src1, phys_src2, width, op, out);
                }
                return;
            }
            int width = zc_ovf_trap_width(c, instr);
            int spill_dst_local = regalloc_get_spill_slot_for_temp(&c->regalloc, instr->temp_dest);
            bool is_spilled = (spill_dst_local >= 0);
            const char *reg = BE(c)->core.get_hw_reg_name(phys_dst);
            int scratch = is_spilled ? BE(c)->scratch_reg2 : BE(c)->scratch_reg1;
            const char *scratch_name = BE(c)->core.get_hw_reg_name(scratch);

            /* Unique label for the trap target (no IR OP_LABEL needed). */
            uint32_t trap_lbl = c->ir.ovf_label++;
            char lbl[32];
            snprintf(lbl, sizeof(lbl), ".Lovf_%u", (unsigned)trap_lbl);

            /* Follow-on (Sprint 166): div-by-zero / shift-count checks.
             * These test a register directly (no OF flag). temp_dest holds
             * the divisor/count temp (set at lowering), so phys_dst is the
             * register to test. */
            int op = (int)instr->imm;
            if (op == ZC_OVF_OP_DIV_ZERO || op == ZC_OVF_OP_REM_ZERO ||
                op == ZC_OVF_OP_SHIFT_COUNT || op == ZC_OVF_OP_NULL_PTR ||
                op == ZC_OVF_OP_VLA_BOUND || op == ZC_OVF_OP_BOOL_ENUM ||
                op == ZC_OVF_OP_PTR_OVERFLOW) {
                if (op == ZC_OVF_OP_DIV_ZERO || op == ZC_OVF_OP_REM_ZERO) {
                    /* test %reg,%reg; jnz .Lskip  (trap if divisor == 0) */
                    fprintf(out, "\ttest\t%%%s,%%%s\n", reg, reg);
                    fprintf(out, "\tjnz\t%s\n", lbl);
                    if (c->opts.sanitize_report)
                        x86asm_emit_san_report_block(c, reg, width, op, out);
                    fprintf(out, "\tud2\n");            /* trap: divisor == 0 */
                    fprintf(out, "%s:\n", lbl);
                    return;
                } else if (op == ZC_OVF_OP_NULL_PTR) {
                    /* test %reg,%reg; jnz .Lskip  (trap if ptr == 0) */
                    fprintf(out, "\ttest\t%%%s,%%%s\n", reg, reg);
                    fprintf(out, "\tjnz\t%s\n", lbl);
                    if (c->opts.sanitize_report)
                        x86asm_emit_san_report_block(c, reg, width, op, out);
                    fprintf(out, "\tud2\n");            /* trap: null ptr */
                    fprintf(out, "%s:\n", lbl);
                    return;
                } else if (op == ZC_OVF_OP_VLA_BOUND) {
                    /* cmp $0,%reg; jg .Lskip  (trap if size <= 0) */
                    fprintf(out, "\tcmp\t$0,%%%s\n", reg);
                    fprintf(out, "\tjg\t%s\n", lbl);
                    if (c->opts.sanitize_report)
                        x86asm_emit_san_report_block(c, reg, width, op, out);
                    fprintf(out, "\tud2\n");            /* trap: size <= 0 */
                    fprintf(out, "%s:\n", lbl);
                    return;
                } else if (op == ZC_OVF_OP_BOOL_ENUM) {
                    /* cmp $1,%reg; jbe .Lskip  (trap if val > 1) */
                    fprintf(out, "\tcmp\t$1,%%%s\n", reg);
                    fprintf(out, "\tjbe\t%s\n", lbl);
                    if (c->opts.sanitize_report)
                        x86asm_emit_san_report_block(c, reg, width, op, out);
                    fprintf(out, "\tud2\n");            /* trap: val > 1 */
                    fprintf(out, "%s:\n", lbl);
                    return;
                } else if (op == ZC_OVF_OP_PTR_OVERFLOW) {
                    const char *rbase = (phys_src1 >= 0) ? BE(c)->core.get_hw_reg_name(phys_src1) : NULL;
                    const char *roff = (phys_src2 >= 0) ? BE(c)->core.get_hw_reg_name(phys_src2) : NULL;
                    if (rbase && roff) {
                        uint32_t neg_lbl = c->ir.ovf_label++;
                        char neg_lbl_s[32];
                        snprintf(neg_lbl_s, sizeof(neg_lbl_s), ".Lovf_%u", (unsigned)neg_lbl);
                        fprintf(out, "\tcmp\t$0,%%%s\n", roff);
                        fprintf(out, "\tjl\t%s\n", neg_lbl_s);
                        fprintf(out, "\tcmp\t%%%s,%%%s\n", rbase, reg);
                        fprintf(out, "\tjae\t%s\n", lbl);
                        if (c->opts.sanitize_report)
                            x86asm_emit_san_report_block(c, reg, width, op, out);
                        fprintf(out, "\tud2\n");
                        fprintf(out, "\tjmp\t%s\n", lbl);
                        fprintf(out, "%s:\n", neg_lbl_s);
                        fprintf(out, "\tcmp\t%%%s,%%%s\n", rbase, reg);
                        fprintf(out, "\tjbe\t%s\n", lbl);
                        if (c->opts.sanitize_report)
                            x86asm_emit_san_report_block(c, reg, width, op, out);
                        fprintf(out, "\tud2\n");
                        fprintf(out, "%s:\n", lbl);
                    } else {
                        fprintf(out, "\ttest\t%%%s,%%%s\n", reg, reg);
                        fprintf(out, "\tjnz\t%s\n", lbl);
                        if (c->opts.sanitize_report)
                            x86asm_emit_san_report_block(c, reg, width, op, out);
                        fprintf(out, "\tud2\n");
                        fprintf(out, "%s:\n", lbl);
                    }
                    return;
                } else { /* ZC_OVF_OP_SHIFT_COUNT */
                    /* Two independent skip-triplets (count bound is the
                     * operand bit width: width*8):
                     *   cmp $0;  jge .L1; <report> ud2; .L1:    (count < 0 -> trap)
                     *   cmp $W;  jl  .L2; <report> ud2; .L2:    (count >= W -> trap) */
                    uint32_t lbl2 = c->ir.ovf_label++;
                    char lbl2s[32];
                    snprintf(lbl2s, sizeof(lbl2s), ".Lovf_%u", (unsigned)lbl2);
                    fprintf(out, "\tcmp\t$0,%%%s\n", reg);
                    fprintf(out, "\tjge\t%s\n", lbl);
                    if (c->opts.sanitize_report)
                        x86asm_emit_san_report_block(c, reg, width, op, out);
                    fprintf(out, "\tud2\n");            /* trap: count < 0 */
                    fprintf(out, "%s:\n", lbl);
                    fprintf(out, "\tcmp\t$%d,%%%s\n", width * 8, reg);
                    fprintf(out, "\tjl\t%s\n", lbl2s);
                    if (c->opts.sanitize_report)
                        x86asm_emit_san_report_block(c, reg, width, op, out);
                    fprintf(out, "\tud2\n");            /* trap: count >= bits */
                    fprintf(out, "%s:\n", lbl2s);
                }
                return;
            }

            if (width >= 8) {
                /* 64-bit: jno skips the trap when no overflow (OF=0).
                 * Overflow (OF=1) falls through to the report block
                 * (when -fsanitize-trap) + ud2 -> SIGILL. */
                fprintf(out, "\tjno\t%s\n", lbl);
                if (c->opts.sanitize_report)
                    x86asm_emit_san_report_block(c, reg, width, op, out);
                fprintf(out, "\tud2\n");
                fprintf(out, "%s:\n", lbl);
            } else {
                /* Narrow: sign-extension round-trip check.
                 * scratch = (reg << (64-N)) >> (64-N) [arithmetic].
                 * If scratch == reg, value fits in N bits -> skip trap.
                 * Otherwise -> overflow -> trap. */
                int shift = 64 - width * 8;
                fprintf(out, "\tmovq\t%%%s,%%%s\n", reg, scratch_name);
                fprintf(out, "\tshl\t$%d,%%%s\n", shift, scratch_name);
                fprintf(out, "\tsar\t$%d,%%%s\n", shift, scratch_name);
                fprintf(out, "\tcmp\t%%%s,%%%s\n", scratch_name, reg);
                fprintf(out, "\tje\t%s\n", lbl);   /* equal (fits): skip trap */
                if (c->opts.sanitize_report)
                    x86asm_emit_san_report_block(c, reg, width, op, out);
                fprintf(out, "\tud2\n");            /* trap on overflow */
                fprintf(out, "%s:\n", lbl);
            }
            return;
        }

        case OP_ASAN_CHECK: {
            const char *reg = BE(c)->core.get_hw_reg_name(phys_src1);
            int size = (int)instr->imm;
            int is_write = (int)instr->imm64;
            uint32_t check_id = c->asm_st.san_check_seq++;
            if (c->tgt.isa == ISA_X86_64) {
                fprintf(out, "\t# AddressSanitizer memory access check\n");
                fprintf(out, "\tmovq\t%%%s, %%r11\n", reg);
                fprintf(out, "\tshrq\t$3, %%r11\n");
                fprintf(out, "\tmovq\t__asan_shadow_offset(%%rip), %%r10\n");
                fprintf(out, "\tmovzbq\t(%%r10, %%r11), %%r10\n");
                fprintf(out, "\ttestq\t%%r10, %%r10\n");
                fprintf(out, "\tjz\t.Lasan_ok_%u\n", check_id);
                fprintf(out, "\tcmpq\t$7, %%r10\n");
                fprintf(out, "\tja\t.Lasan_fail_%u\n", check_id);
                fprintf(out, "\tmovq\t%%%s, %%r11\n", reg);
                fprintf(out, "\tandq\t$7, %%r11\n");
                fprintf(out, "\taddq\t$%d, %%r11\n", size);
                fprintf(out, "\tcmpq\t%%r10, %%r11\n");
                fprintf(out, "\tjbe\t.Lasan_ok_%u\n", check_id);
                fprintf(out, ".Lasan_fail_%u:\n", check_id);
                fprintf(out, "\tmovq\t%%%s, %%rdi\n", reg);
                fprintf(out, "\tmovq\t$%d, %%rsi\n", size);
                fprintf(out, "\tmovl\t$%d, %%edx\n", is_write);
                fprintf(out, "\tmovl\t%%r10d, %%ecx\n");
                fprintf(out, "\tcall\t__asan_report_error\n");
                fprintf(out, ".Lasan_ok_%u:\n", check_id);
            } else if (BE(c)->core.emit_asan_check_asm) {
                BE(c)->core.emit_asan_check_asm(c, phys_src1, size, is_write, out);
            }
            return;
        }

        case OP_MUL:
            if (BE(c)->core.emit_mul_asm) {
                BE(c)->core.emit_mul_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_DIV:
            if (BE(c)->core.emit_div_asm) {
                c->lowering.div_is_unsigned = zc_div_is_unsigned(c, instr);
                BE(c)->core.emit_div_asm(c, phys_dst, phys_src1, phys_src2, out);
                c->lowering.div_is_unsigned = 0;
            }
            return;

        case OP_MOD:
            if (BE(c)->core.emit_mod_asm) {
                c->lowering.div_is_unsigned = zc_div_is_unsigned(c, instr);
                BE(c)->core.emit_mod_asm(c, phys_dst, phys_src1, phys_src2, out);
                c->lowering.div_is_unsigned = 0;
            }
            return;

        case OP_AND:
            if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm_asm) {
                BE(c)->core.emit_alu_imm_asm(c, instr->op, phys_dst, phys_src1, instr->imm64, out);
                return;
            }
            if (BE(c)->core.emit_and_asm) {
                BE(c)->core.emit_and_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_OR:
            if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm_asm) {
                BE(c)->core.emit_alu_imm_asm(c, instr->op, phys_dst, phys_src1, instr->imm64, out);
                return;
            }
            if (BE(c)->core.emit_or_asm) {
                BE(c)->core.emit_or_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_XOR:
            if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm_asm) {
                BE(c)->core.emit_alu_imm_asm(c, instr->op, phys_dst, phys_src1, instr->imm64, out);
                return;
            }
            if (BE(c)->core.emit_xor_asm) {
                BE(c)->core.emit_xor_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_SHL:
            if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm_asm) {
                BE(c)->core.emit_alu_imm_asm(c, instr->op, phys_dst, phys_src1, instr->imm64, out);
                return;
            }
            if (BE(c)->core.emit_shl_asm) {
                BE(c)->core.emit_shl_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_SHR:
            if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm_asm) {
                BE(c)->core.emit_alu_imm_asm(c, instr->op, phys_dst, phys_src1, instr->imm64, out);
                return;
            }
            if (BE(c)->core.emit_shr_asm) {
                BE(c)->core.emit_shr_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_SAR:
            if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_alu_imm_asm) {
                BE(c)->core.emit_alu_imm_asm(c, instr->op, phys_dst, phys_src1, instr->imm64, out);
                return;
            }
            if (BE(c)->core.emit_sar_asm) {
                BE(c)->core.emit_sar_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_NEG:
            if (BE(c)->core.emit_neg_asm) {
                BE(c)->core.emit_neg_asm(c, phys_dst, phys_src1, out);
            }
            return;

        /* In-place ALU ops (Sprint 40: previously fell through to the
         * `# UNKNOWN` default, making -S output silently wrong). */
        case OP_ADD_IMM:
            if (BE(c)->core.emit_add_imm_asm) {
                BE(c)->core.emit_add_imm_asm(c, phys_dst, instr->imm, out);
            }
            return;

        case OP_SUB_IMM:
            if (BE(c)->core.emit_sub_imm_asm) {
                BE(c)->core.emit_sub_imm_asm(c, phys_dst, instr->imm, out);
            }
            return;

        case OP_INC:
            if (BE(c)->core.emit_inc_asm) {
                BE(c)->core.emit_inc_asm(c, phys_dst, out);
            }
            return;

        case OP_DEC:
            if (BE(c)->core.emit_dec_asm) {
                BE(c)->core.emit_dec_asm(c, phys_dst, out);
            }
            return;

        case OP_NOT:
            if (BE(c)->core.emit_not_asm) {
                BE(c)->core.emit_not_asm(c, phys_dst, phys_src1, out);
            }
            return;

        /* Logical NOT: zero-test src + setcc EQ - mirrors the MC emitter
         * (OP_LNOT in lowering/mc/control.c). Goes through the same state +
         * hooks as OP_CMP_ZERO: the old body printed x86 `testq` text for
         * every target and never recorded cmp_src1/2, so on riscv32 the
         * cond_set materialized flags from stale state (a bogus sub). */
        case OP_LNOT: {
            RegClass rc0 = regalloc_get_class_for_temp(&c->regalloc, instr->temp_src1);
            c->lowering.cmp_src1 = phys_src1;
            c->lowering.cmp_src2 = 0;  /* zero register */
            c->lowering.cmp_is_fp = (rc0 == REG_CLASS_XMM || rc0 == REG_CLASS_VEC);
            c->lowering.cmp_is_64 = 0;  /* a 32-bit zero test (Sprint 170) */
            if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                /* RISC-V flags materialization: state recorded in c->lowering */
            } else {
                emit_test_zero_asm(c, phys_src1, out);
            }
            if (BE(c)->core.emit_cond_set_asm) {
                BE(c)->core.emit_cond_set_asm(c, phys_dst, CC_EQ, out);
            }
            return;
        }

        /* In-place width extension: dst is the value register, src is its
         * (expected identical) physical register. */
        case OP_SEXT8:
        case OP_SEXT16:
        case OP_SEXT32:
        case OP_ZEXT8:
        case OP_ZEXT16:
        case OP_ZEXT32: {
            /* Width from the opcode (same mapping as the MC path in
             * lowering/mc/mc.c - the opcodes are consecutive, not
             * interleaved, so no /2). */
            int width = (instr->op == OP_SEXT16 || instr->op == OP_ZEXT16) ? 2
                         : (instr->op == OP_SEXT32 || instr->op == OP_ZEXT32) ? 4 : 1;
            int sign = (instr->op >= OP_SEXT8 && instr->op <= OP_SEXT32) ? 1 : 0;
            if (BE(c)->core.emit_extend_asm) {
                BE(c)->core.emit_extend_asm(c, phys_dst, phys_src1, width, sign, out);
            }
            return;
        }

        /* Comparison */
        case OP_CMP: {
            /* Float compare (ucomisd / fcmp) when either operand is an
             * FP-class temp - mirrors the MC emitter's dispatch. */
            RegClass rc1 = regalloc_get_class_for_temp(&c->regalloc, instr->temp_src1);
            RegClass rc2 = regalloc_get_class_for_temp(&c->regalloc, instr->temp_src2);
            int cmp_fp = (rc1 == REG_CLASS_XMM || rc1 == REG_CLASS_VEC ||
                          rc2 == REG_CLASS_XMM || rc2 == REG_CLASS_VEC);
            c->lowering.cmp_is_fp = cmp_fp;
            c->lowering.cmp_is_64 = 0;  /* a 32-bit compare (Sprint 170) */
            c->lowering.cmp_src1 = phys_src1;
            c->lowering.cmp_src2 = phys_src2;
            /* Sprint 492: immediate-form compare (folded MOV_IMM src2). */
            int cmp_imm = (instr->temp_src2 == TEMP_NONE) && BE(c)->core.emit_cmp_imm_asm;
            if (cmp_imm) c->lowering.cmp_src2 = -1;
            /* Sprint 491: when this compare feeds a fused JCOND directly,
             * the JCOND case emits the compare itself; skip the standalone
             * emission (the recording above still runs - the RISC-V JCOND
             * path materializes from it). */
            {
                const Instr *all = ir_get_buffer(c);
                size_t total = ir_get_count(c);
                for (size_t nx = idx + 1; nx < total; nx++) {
                    if (all[nx].op == OP_NOP || all[nx].op == OP_DEAD) continue;
                    if (all[nx].op == OP_JCOND && all[nx].temp_src1 == instr->temp_src1 &&
                        all[nx].temp_src2 == instr->temp_src2 &&
                        (all[nx].temp_src2 != TEMP_NONE || all[nx].imm64 == instr->imm64)) return;
                    break;
                }
            }
            if (cmp_imm) {
                BE(c)->core.emit_cmp_imm_asm(c, phys_src1, instr->imm64, out);
            } else if (cmp_fp && BE(c)->core.emit_fp_cmp_asm) {
                BE(c)->core.emit_fp_cmp_asm(c, phys_src1, phys_src2, out);
            } else if (BE(c)->core.emit_cmp_asm) {
                BE(c)->core.emit_cmp_asm(c, phys_src1, phys_src2, out);
            }
            return;
        }
        case OP_X86_ROL64_IMM: x86_emit_rol64_imm_asm(c, phys_dst, phys_src1, (uint16_t)instr->imm, out); return;
        case OP_X86_CMOV_GT: x86_emit_cmov_gt_asm(c, phys_dst, phys_src1, phys_src2, out); return;
        case OP_X86_STMXCSR: x86_emit_stmxcsr_asm(c, phys_src1, out); return;
        case OP_X86_DUP_F64: x86_emit_dup_f64_asm(c, phys_dst, phys_src1, out); return;
        case OP_AARCH64_READ_FPCR: aarch64_emit_read_fpcr_asm(c, phys_dst, out); return;
        case OP_AARCH64_LD1_F64X2: aarch64_emit_ld1_f64x2_asm(c, phys_dst, phys_src1, instr->imm != 0, out); return;
        case OP_AARCH64_ST1_F64X2: aarch64_emit_st1_f64x2_asm(c, phys_src2, phys_src1, out); return;
        case OP_COND_SET:
            if (BE(c)->core.emit_cond_set_asm) {
                BE(c)->core.emit_cond_set_asm(c, phys_dst, instr->cond, out);
            }
            return;
        /* CMP_ZERO: compare reg against 0 - sets the condition for the
         * following OP_COND_SET. Used by !expr / expr==0 / expr!=0 / && / ||.
         * ISA-specific: x86 `testq`, aarch64 `cmp r,#0` (flags for cset),
         * riscv flags materialization via c->lowering.cmp_src1/2. */
        case OP_CMP_ZERO: {
            RegClass rc0 = regalloc_get_class_for_temp(&c->regalloc, instr->temp_src1);
            c->lowering.cmp_src1 = phys_src1;
            c->lowering.cmp_src2 = 0;  /* zero register */
            c->lowering.cmp_is_fp = (rc0 == REG_CLASS_XMM || rc0 == REG_CLASS_VEC);
            c->lowering.cmp_is_64 = 0;  /* a 32-bit zero test (Sprint 170) */
            if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                /* RISC-V flags materialization: state recorded in c->lowering */
            } else {
                emit_test_zero_asm(c, phys_src1, out);
            }
            return;
        }

        /* Control Flow */
        case OP_LABEL:
            /* Sprint 99: a nonlocal-goto landing point in a frame-pointer-
             * omitted function re-establishes the entry-time FP register;
             * the label must point AT the restore (record first, emit
             * second). MC counterpart in lowering/mc/mc.c. */
            bool nl_landing = false;
            if (c->lowering.omit_frame_pointer && c->lowering.fp_snap_off > 0 &&
                BE(c)->core.emit_load_asm) {
                const ZeroCCFunction *lf = &c->syms.functions[func_idx];
                for (int li = 0; li < lf->nl_label_count; li++) {
                    if (lf->nl_label_ir[li] == (uint32_t)instr->label_idx) {
                        nl_landing = true;
                        break;
                    }
                }
            }
            if (nl_landing && BE(c)->core.emit_label_asm) {
                char lbl_buf[64];
                snprintf(lbl_buf, sizeof(lbl_buf), ".L%zu_%u", func_idx, (unsigned)instr->label_idx);
                BE(c)->core.emit_label_asm(c, lbl_buf, out);
                BE(c)->core.emit_load_asm(c, BE(c)->fp_reg, zero_cc_frame_base_reg(c),
                                     zero_cc_frame_disp(c, -c->lowering.fp_snap_off), out);
            } else if (BE(c)->core.emit_label_asm) {
                char lbl_buf[64];
                snprintf(lbl_buf, sizeof(lbl_buf), ".L%zu_%u", func_idx, (unsigned)instr->label_idx);
                BE(c)->core.emit_label_asm(c, lbl_buf, out);
            }
            return;

        case OP_JMP: {
            /* Fallthrough optimization: skip jump if next active instruction is target label */
            size_t count = ir_get_count(c);
            const Instr *buf = ir_get_buffer(c);
            size_t next_idx = idx + 1;
            while (next_idx < count && (buf[next_idx].op == OP_DEAD || buf[next_idx].op == OP_NOP)) {
                next_idx++;
            }
            if (next_idx < count && buf[next_idx].op == OP_LABEL && buf[next_idx].label_idx == instr->label_idx) {
                return;
            }
            /* Option 2: Inline epilogue on early returns when no static-local mirror or CSR restore is required */
            if (instr->label_idx == c->lowering.epilogue_label &&
                !c->lowering.has_stack_protector &&
                c->lowering.static_local_rt_off == 0 &&
                c->regalloc.used_callee_saved_gpr_mask == 0 &&
                BE(c)->core.emit_epilogue_asm) {
                BE(c)->core.emit_epilogue_asm(c);
                return;
            }
            if (BE(c)->core.emit_jmp_asm) {
                char lbl_buf[64];
                snprintf(lbl_buf, sizeof(lbl_buf), ".L%zu_%u", func_idx, (unsigned)instr->label_idx);
                BE(c)->core.emit_jmp_asm(c, lbl_buf, out);
            }
            return;
        }

        case OP_JE:
            if (BE(c)->core.emit_jeq_asm) {
                char lbl_buf[64];
                snprintf(lbl_buf, sizeof(lbl_buf), ".L%zu_%u", func_idx, (unsigned)instr->label_idx);
                const char *src_name = BE(c)->core.get_hw_reg_name(phys_src1);
                if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                    fprintf(out, "\tbeq\t%s, zero, %s\n", src_name, lbl_buf);
                    return;
                }
                emit_test_zero_asm(c, phys_src1, out);
                BE(c)->core.emit_jeq_asm(c, lbl_buf, out);
            }
            return;

        case OP_JNE:
            if (BE(c)->core.emit_jne_asm) {
                char lbl_buf[64];
                snprintf(lbl_buf, sizeof(lbl_buf), ".L%zu_%u", func_idx, (unsigned)instr->label_idx);
                const char *src_name = BE(c)->core.get_hw_reg_name(phys_src1);
                if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                    fprintf(out, "\tbne\t%s, zero, %s\n", src_name, lbl_buf);
                    return;
                }
                emit_test_zero_asm(c, phys_src1, out);
                BE(c)->core.emit_jne_asm(c, lbl_buf, out);
            }
            return;

        case OP_JL:
            if (BE(c)->core.emit_jlt_asm) {
                char lbl_buf[64];
                snprintf(lbl_buf, sizeof(lbl_buf), ".L%zu_%u", func_idx, (unsigned)instr->label_idx);
                emit_cmp_regs_asm(c, phys_src1, phys_src2, out);
                BE(c)->core.emit_jlt_asm(c, lbl_buf, out);
            }
            return;

        case OP_JLE:
            if (BE(c)->core.emit_jle_asm) {
                char lbl_buf[64];
                snprintf(lbl_buf, sizeof(lbl_buf), ".L%zu_%u", func_idx, (unsigned)instr->label_idx);
                emit_cmp_regs_asm(c, phys_src1, phys_src2, out);
                BE(c)->core.emit_jle_asm(c, lbl_buf, out);
            }
            return;

        case OP_JG:
            if (BE(c)->core.emit_jgt_asm) {
                char lbl_buf[64];
                snprintf(lbl_buf, sizeof(lbl_buf), ".L%zu_%u", func_idx, (unsigned)instr->label_idx);
                emit_cmp_regs_asm(c, phys_src1, phys_src2, out);
                BE(c)->core.emit_jgt_asm(c, lbl_buf, out);
            }
            return;

        case OP_JCOND:
            if (BE(c)->core.emit_jeq_asm || BE(c)->core.emit_jne_asm || BE(c)->core.emit_jlt_asm ||
                BE(c)->core.emit_jle_asm || BE(c)->core.emit_jgt_asm || BE(c)->core.emit_jge_asm) {
                char lbl_buf[64];
                snprintf(lbl_buf, sizeof(lbl_buf), ".L%zu_%u", func_idx, (unsigned)instr->label_idx);
                if (!x86_fib_emit_counter32(c, instr, phys_src1, out)) {
                    if (instr->temp_src2 == TEMP_NONE && BE(c)->core.emit_cmp_imm_asm)
                        BE(c)->core.emit_cmp_imm_asm(c, phys_src1, instr->imm64, out);
                    else emit_cmp_regs_asm(c, phys_src1, phys_src2, out);
                }
                switch (instr->cond) {
                    case 0: if (BE(c)->core.emit_jlt_asm) BE(c)->core.emit_jlt_asm(c, lbl_buf, out); break;
                    case 1: if (BE(c)->core.emit_jle_asm) BE(c)->core.emit_jle_asm(c, lbl_buf, out); break;
                    case 2: if (BE(c)->core.emit_jgt_asm) BE(c)->core.emit_jgt_asm(c, lbl_buf, out); break;
                    case 3: if (BE(c)->core.emit_jge_asm) BE(c)->core.emit_jge_asm(c, lbl_buf, out); break;
                    case 4: if (BE(c)->core.emit_jeq_asm) BE(c)->core.emit_jeq_asm(c, lbl_buf, out); break;
                    case 5: if (BE(c)->core.emit_jne_asm) BE(c)->core.emit_jne_asm(c, lbl_buf, out); break;
                    default: { /* Sprint 525: unsigned 6-9, no backend hook */
                        static const char *cc[4][4] = {{"jb","jbe","ja","jae"},
                            {"b.lo","b.ls","b.hi","b.hs"}, {"bcc","bls","bhi","bcs"},
                            {"bltu","bleu","bgtu","bgeu"}};
                        int u = instr->cond - 6;
                        int t = (c->tgt.isa == ISA_AARCH64) ? 1 : (c->tgt.isa == ISA_AARCH32) ? 2
                              : (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) ? 3 : 0;
                        if (u < 0 || u > 3) break;
                        if (t == 3) fprintf(out, "\t%s\t%s, %s, %s\n", cc[t][u],
                            BE(c)->core.get_hw_reg_name(phys_src1),
                            BE(c)->core.get_hw_reg_name(phys_src2), lbl_buf);
                        else fprintf(out, "\t%s\t%s\n", cc[t][u], lbl_buf);
                        break;
                    }
                }
            }
            return;

        case OP_LEA_RIP: {
            size_t rodata_offset = (size_t)instr->imm64;
            const char *dst_name = BE(c)->core.get_hw_reg_name(phys_dst);
            if (c->tgt.isa == ISA_AARCH64) {
                fprintf(out, "\tadrp\t%s, .Lrodata+%zu\n", dst_name, rodata_offset);
                fprintf(out, "\tadd\t%s, %s, :lo12:.Lrodata+%zu\n", dst_name, dst_name, rodata_offset);
            } else if (c->tgt.isa == ISA_AARCH32) {
                if (rodata_offset == 0) {
                    fprintf(out, "\tmovw\t%s, #:lower16:.Lrodata\n", dst_name);
                    fprintf(out, "\tmovt\t%s, #:upper16:.Lrodata\n", dst_name);
                } else {
                    fprintf(out, "\tmovw\t%s, #:lower16:.Lrodata+%zu\n", dst_name, rodata_offset);
                    fprintf(out, "\tmovt\t%s, #:upper16:.Lrodata+%zu\n", dst_name, rodata_offset);
                }
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                /* NOTE: `lla dst, .Lrodata+off` (and %pcrel_hi(sym+off)) are
                 * broken in binutils 2.41 for symbol+offset references on
                 * RISC-V (LO12 reloc references a phantom .L0, address comes
                 * out off by one). Use a plain-label load + immediate add. */
                if (rodata_offset == 0) {
                    fprintf(out, "\tlla\t%s, .Lrodata\n", dst_name);
                } else if (phys_dst != 5 /* t0 */) {
                    if (rodata_offset <= 2047) {
                        fprintf(out, "\tlla\tt0, .Lrodata\n");
                        fprintf(out, "\taddi\t%s, t0, %zu\n", dst_name, rodata_offset);
                    } else {
                        fprintf(out, "\tlla\tt0, .Lrodata\n");
                        fprintf(out, "\tli\tt1, %zu\n", rodata_offset);
                        fprintf(out, "\tadd\t%s, t0, t1\n", dst_name);
                    }
                } else {
                    /* dst is t0: use t1 as the base holder */
                    if (rodata_offset <= 2047) {
                        fprintf(out, "\tlla\tt1, .Lrodata\n");
                        fprintf(out, "\taddi\tt0, t1, %zu\n", rodata_offset);
                    } else {
                        fprintf(out, "\tlla\tt1, .Lrodata\n");
                        fprintf(out, "\tli\tt2, %zu\n", rodata_offset);
                        fprintf(out, "\tadd\tt0, t1, t2\n");
                    }
                }
            } else {
                fprintf(out, "\tleaq\t.Lrodata+%zu(%%rip),%%%s\n", rodata_offset, dst_name);
            }
            return;
        }

        case OP_LEA_LABEL: {
            char lbl_buf[64];
            /* imm64 != 0: cross-scope `&&label` - the label symbol belongs
             * to the ANCESTOR function (1-based owner fn index, so 0 keeps
             * meaning the current function); the asm labels are
             * .L<func>_<ir> in the single .s output, so reference the
             * owner's label directly. */
            size_t owner = (instr->imm64 != 0) ? (size_t)(instr->imm64 - 1) : (size_t)func_idx;
            snprintf(lbl_buf, sizeof(lbl_buf), ".L%zu_%u", owner, (unsigned)instr->label_idx);
            const char *dst_name = BE(c)->core.get_hw_reg_name(phys_dst);
            if (c->tgt.isa == ISA_AARCH64) {
                fprintf(out, "\tadrp\t%s, %s\n", dst_name, lbl_buf);
                fprintf(out, "\tadd\t%s, %s, :lo12:%s\n", dst_name, dst_name, lbl_buf);
            } else if (c->tgt.isa == ISA_AARCH32) {
                fprintf(out, "\tmovw\t%s, #:lower16:%s\n", dst_name, lbl_buf);
                fprintf(out, "\tmovt\t%s, #:upper16:%s\n", dst_name, lbl_buf);
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                fprintf(out, "\tlla\t%s, %s\n", dst_name, lbl_buf);
            } else {
                fprintf(out, "\tleaq\t%s(%%rip),%%%s\n", lbl_buf, dst_name);
            }
            return;
        }

        case OP_JMP_INDIRECT: {
            const char *src_name = BE(c)->core.get_hw_reg_name(phys_src1);
            if (c->tgt.isa == ISA_AARCH64) {
                fprintf(out, "\tbr\t%s\n", src_name);
            } else if (c->tgt.isa == ISA_AARCH32) {
                fprintf(out, "\tbx\t%s\n", src_name);
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                fprintf(out, "\tjr\t%s\n", src_name);
            } else {
                fprintf(out, "\tjmp\t*%%%s\n", src_name);
            }
            return;
        }

        case OP_NONLOCAL_GOTO: {
            /* Sprint 99: asm labels are deterministic (.L<func>_<ir>) in the
             * single .s output, so the jump is a plain branch to the
             * ancestor's label after restoring its (FP, SP). */
            char tlbl[64];
            snprintf(tlbl, sizeof(tlbl), ".L%zu_%u",
                     (size_t)instr->imm64, (unsigned)instr->label_idx);
            const char *r1 = BE(c)->core.get_hw_reg_name(phys_src1);
            const char *r2 = BE(c)->core.get_hw_reg_name(phys_src2);
            if (c->tgt.isa == ISA_AARCH64) {
                fprintf(out, "\tmov\tx29, %s\n\tmov\tsp, %s\n\tb\t%s\n", r1, r2, tlbl);
            } else if (c->tgt.isa == ISA_AARCH32) {
                fprintf(out, "\tmov\tr11, %s\n\tmov\tsp, %s\n\tb\t%s\n", r1, r2, tlbl);
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                fprintf(out, "\tmv\ts0, %s\n\tmv\tsp, %s\n\tj\t%s\n", r1, r2, tlbl);
            } else {
                fprintf(out, "\tmov\t%%%s, %%rbp\n\tmov\t%%%s, %%rsp\n\tjmp\t%s\n", r1, r2, tlbl);
            }
            return;
        }

        case OP_SETJMP: {
            int s2 = BE(c)->scratch_reg2;
            int ret_reg = BE(c)->core.get_int_reg ? BE(c)->core.get_int_reg(VREG_0) : 0;
            int32_t w = (int32_t)zc_target_slot_size(c);
            char lbl_buf[64];
            snprintf(lbl_buf, sizeof(lbl_buf), ".Lsetjmp_%zu_%u", func_idx, (unsigned)instr->label_idx);
            const char *s2_name = BE(c)->core.get_hw_reg_name(s2);
            BE(c)->core.emit_store_asm(c, BE(c)->fp_reg, phys_src1, 0, out);
            BE(c)->core.emit_mov_reg_asm(c, s2, BE(c)->sp_reg, out);
            BE(c)->core.emit_store_asm(c, s2, phys_src1, 2 * w, out);
            if (c->tgt.isa == ISA_AARCH64) {
                fprintf(out, "\tadr\t%s, %s\n", s2_name, lbl_buf);
            } else if (c->tgt.isa == ISA_AARCH32) {
                fprintf(out, "\tmovw\t%s, #:lower16:%s\n", s2_name, lbl_buf);
                fprintf(out, "\tmovt\t%s, #:upper16:%s\n", s2_name, lbl_buf);
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                fprintf(out, "\tlla\t%s, %s\n", s2_name, lbl_buf);
            } else {
                fprintf(out, "\tleaq\t%s(%%rip), %%%s\n", lbl_buf, s2_name);
            }
            BE(c)->core.emit_store_asm(c, s2, phys_src1, 1 * w, out);
            BE(c)->core.emit_mov_imm_asm(c, ret_reg, 0, out);
            fprintf(out, "%s:\n", lbl_buf);
            return;
        }

        case OP_LONGJMP: {
            int s1 = BE(c)->scratch_reg1;
            int s2 = BE(c)->scratch_reg2;
            int ret_reg = BE(c)->core.get_int_reg ? BE(c)->core.get_int_reg(VREG_0) : 0;
            int32_t w = (int32_t)zc_target_slot_size(c);
            const char *s2_name = BE(c)->core.get_hw_reg_name(s2);
            if (s1 != phys_src1) {
                BE(c)->core.emit_mov_reg_asm(c, s1, phys_src1, out);
            }
            if (ret_reg != phys_src2) {
                BE(c)->core.emit_mov_reg_asm(c, ret_reg, phys_src2, out);
            }
            BE(c)->core.emit_load_asm(c, BE(c)->fp_reg, s1, 0, out);
            BE(c)->core.emit_load_asm(c, s2, s1, 2 * w, out);
            BE(c)->core.emit_mov_reg_asm(c, BE(c)->sp_reg, s2, out);
            BE(c)->core.emit_load_asm(c, s2, s1, 1 * w, out);
            if (c->tgt.isa == ISA_AARCH64) {
                fprintf(out, "\tbr\t%s\n", s2_name);
            } else if (c->tgt.isa == ISA_AARCH32) {
                fprintf(out, "\tbx\t%s\n", s2_name);
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                fprintf(out, "\tjr\t%s\n", s2_name);
            } else {
                fprintf(out, "\tjmp\t*%%%s\n", s2_name);
            }
            return;
        }

        case OP_MOV_GLOBAL: {
            const char *symbol_name = (const char *)(intptr_t)instr->imm64;
            if (c->out.reloc_count < ZERO_CC_MAX_RELOCS && symbol_name && symbol_name[0]) {
                ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
                r->text_patch_offset = 0;
                snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", symbol_name);
                r->is_call = false;
                r->is_tls = false;
            }
            const char *dst_name = BE(c)->core.get_hw_reg_name(phys_dst);
            if (c->tgt.isa == ISA_AARCH64) {
                fprintf(out, "\tadrp\t%s, %s\n", dst_name, symbol_name);
                fprintf(out, "\tadd\t%s, %s, :lo12:%s\n", dst_name, dst_name, symbol_name);
            } else if (c->tgt.isa == ISA_AARCH32) {
                fprintf(out, "\tmovw\t%s, #:lower16:%s\n", dst_name, symbol_name);
                fprintf(out, "\tmovt\t%s, #:upper16:%s\n", dst_name, symbol_name);
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                fprintf(out, "\tlla\t%s, %s\n", dst_name, symbol_name);
            } else {
                fprintf(out, "\tleaq\t%s(%%rip),%%%s\n", symbol_name, dst_name);
            }
            return;
        }

        case OP_TLS_LEA: {
            /* Address of a _Thread_local static (initial-exec, x86-64):
             * the canonical GCC idiom - load the thread pointer, then add
             * the @tpoff displacement (the assembler emits TPOFF32). */
            const char *symbol_name = (const char *)(intptr_t)instr->imm64;
            if (c->out.reloc_count < ZERO_CC_MAX_RELOCS && symbol_name && symbol_name[0]) {
                ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
                r->text_patch_offset = 0;
                snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", symbol_name);
                r->is_call = false;
                r->is_tls = true;
            }
            const char *dst_name = BE(c)->core.get_hw_reg_name(phys_dst);
            if (c->tgt.isa != ISA_X86_64) {
                /* Unreachable: the TLS backend rejects other ISAs. */
                fprintf(out, "\tmovq\t$0,%%%s\n", dst_name);
                return;
            }
            fprintf(out, "\tmovq\t%%fs:0,%%%s\n", dst_name);
            fprintf(out, "\tleaq\t%s@tpoff(%%%s),%%%s\n", symbol_name, dst_name, dst_name);
            return;
        }

        case OP_CALL: {
            /* Get function name from imm64 (stored as pointer) */
            const char *func_name = (const char *)(intptr_t)instr->imm64;
            if (c->out.reloc_count < ZERO_CC_MAX_RELOCS && func_name && func_name[0]) {
                ZeroCCReloc *r = &c->out.relocs[c->out.reloc_count++];
                r->text_patch_offset = 0;
                snprintf(r->target_symbol, sizeof(r->target_symbol), "%s", func_name);
                r->is_call = true;
                r->is_tls = false;
            }

            /* Collect call arguments: args 0/1 from OP_CALL itself,
             * args 2+ from OP_CALL_ARG pseudo-instructions that follow
             * in the stream (Sprint 151c). */
            int call_arg_count = (instr->temp_dest == TEMP_NONE) ? 0 : (int)instr->temp_dest;
            int unpacked_temps[IR_CALL_MAX_ARGS];
            int unpacked_is_fp[IR_CALL_MAX_ARGS];
            int unpacked_stack_pos[IR_CALL_MAX_ARGS];
            for (int a = 0; a < IR_CALL_MAX_ARGS; a++) {
                unpacked_temps[a] = 0;
                unpacked_is_fp[a] = 0;
                unpacked_stack_pos[a] = 255;
            }
            int n = 0;
            if (call_arg_count > 0 && instr->temp_src1 != TEMP_NONE) {
                unpacked_temps[n] = (int)instr->temp_src1;
                unpacked_is_fp[n] = instr->cond;   /* Sprint 151c: is_fp of arg 0 */
                /* Sprint 158: arg 0/1 stack positions in imm (255 = register). */
                unpacked_stack_pos[n] = (uint8_t)(instr->imm & 0xFF);
                n++;
            }
            if (call_arg_count > 1 && instr->temp_src2 != TEMP_NONE) {
                unpacked_temps[n] = (int)instr->temp_src2;
                unpacked_is_fp[n] = instr->width;  /* Sprint 151c: is_fp of arg 1 */
                unpacked_stack_pos[n] = (uint8_t)((instr->imm >> 8) & 0xFF);
                n++;
            }
            for (int a = 2; a < call_arg_count && n < IR_CALL_MAX_ARGS; a++) {
                size_t ca_idx = idx + 1 + (a - 2);
                if (ca_idx >= ir_get_count(c)) break;
                const Instr *ca_instr = ir_get(c, ca_idx);
                if (ca_instr->op != OP_CALL_ARG) break;
                unpacked_temps[n] = (int)ca_instr->temp_src1;
                unpacked_is_fp[n] = ca_instr->cond;
                unpacked_stack_pos[n] = ca_instr->width;
                n++;
            }

            if (BE(c)->core.emit_call_asm) {
                if (c->tgt.isa == ISA_X86_64 && (instr->alias_group & X86_FIB_LEA_ARG)) {
                    x86_fib_emit_arg(c, instr, out);
                    n = 0;
                }
                c->lowering.current_call_is_sibling = ((instr->alias_group & ZC_CALL_FLAG_SIBLING) != 0);
                c->lowering.current_call_is_ms_abi = ((instr->alias_group & ZC_CALL_FLAG_MS_ABI) != 0);
                IRCallMeta meta;
                ir_call_meta_collect(c, idx, &meta);
                c->asm_st.cur_call_meta = &meta;
                BE(c)->core.emit_call_asm(c, func_name, n, unpacked_temps, unpacked_is_fp, unpacked_stack_pos, out);
                c->asm_st.cur_call_meta = NULL;
                c->lowering.current_call_is_sibling = false;
                c->lowering.current_call_is_ms_abi = false;
            }
            return;
        }

        case OP_SYSCALL: {
            /* OS syscall intrinsic - same argument packing as OP_CALL. */
            int s_arg_count = (int)instr->temp_dest;
            int unpacked_temps[IR_CALL_MAX_ARGS];
            int n = 0;
            if (s_arg_count > 0 && instr->temp_src1 != TEMP_NONE) {
                unpacked_temps[n++] = (int)instr->temp_src1;
            }
            if (s_arg_count > 1 && instr->temp_src2 != TEMP_NONE && n < 7) {
                unpacked_temps[n++] = (int)instr->temp_src2;
            }
            for (int a = 2; a < s_arg_count && n < 7; a++) {
                size_t ca_idx = idx + 1 + (a - 2);
                if (ca_idx >= ir_get_count(c)) break;
                const Instr *ca_instr = ir_get(c, ca_idx);
                if (ca_instr->op != OP_CALL_ARG) break;
                if (ca_instr->cond != 0) continue; /* syscall args are integer */
                unpacked_temps[n++] = (int)ca_instr->temp_src1;
            }
            if (BE(c)->core.emit_syscall_asm) {
                BE(c)->core.emit_syscall_asm(c, n, unpacked_temps, out);
            } else {
                fprintf(out, "\t# SYSCALL (unsupported on this target)\n");
            }
            return;
        }

        case OP_CLONE: {
            int s_arg_count = (int)instr->temp_dest;
            int unpacked_temps[IR_CALL_MAX_ARGS];
            int n = 0;
            if (s_arg_count > 0 && instr->temp_src1 != TEMP_NONE) {
                unpacked_temps[n++] = (int)instr->temp_src1;
            }
            if (s_arg_count > 1 && instr->temp_src2 != TEMP_NONE && n < 5) {
                unpacked_temps[n++] = (int)instr->temp_src2;
            }
            for (int a = 2; a < s_arg_count && n < 5; a++) {
                size_t ca_idx = idx + 1 + (a - 2);
                if (ca_idx >= ir_get_count(c)) break;
                const Instr *ca_instr = ir_get(c, ca_idx);
                if (ca_instr->op != OP_CALL_ARG) break;
                if (ca_instr->cond != 0) continue; /* clone args are integer */
                unpacked_temps[n++] = (int)ca_instr->temp_src1;
            }
            if (BE(c)->core.emit_clone_asm) {
                BE(c)->core.emit_clone_asm(c, n, unpacked_temps, out);
            } else {
                fprintf(out, "\t# CLONE (unsupported on this target)\n");
            }
            return;
        }

        case OP_RET:
            if (BE(c)->core.emit_ret_asm) {
                BE(c)->core.emit_ret_asm(c, out);
            }
            return;

        /* Floating Point */
        case OP_FLOAD:
            if (BE(c)->core.emit_load_fp_asm) {
                BE(c)->core.emit_load_fp_asm(c, phys_dst, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, (int32_t)instr->imm64), out);
            }
            return;

        case OP_FSTORE:
            if (BE(c)->core.emit_store_fp_asm) {
                BE(c)->core.emit_store_fp_asm(c, phys_src1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, (int32_t)instr->imm64), out);
            }
            return;

        /* x87 80-bit extended ops for long-double ABI interop (x86-64 SysV). */
        case OP_FLD_M64REAL: {
            const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
            int32_t disp = zero_cc_frame_disp(c, (int32_t)instr->imm64);
            fprintf(out, "\tfldl\t%d(%%%s)\n", disp, base_name);
            return;
        }
        case OP_FSTP_M64REAL: {
            const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
            int32_t disp = zero_cc_frame_disp(c, (int32_t)instr->imm64);
            fprintf(out, "\tfstpl\t%d(%%%s)\n", disp, base_name);
            return;
        }
        case OP_FSTP_M80REAL: {
            const char *base_name = BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c));
            int32_t disp = zero_cc_frame_disp(c, (int32_t)instr->imm64);
            fprintf(out, "\tfstpt\t%d(%%%s)\n", disp, base_name);
            return;
        }
        case OP_FLD_M80REAL: fprintf(out, "\tfldt\t%d(%%%s)\n", zero_cc_frame_disp(c, (int32_t)instr->imm64), BE(c)->core.get_hw_reg_name(zero_cc_frame_base_reg(c))); return;
        case OP_FADD:
            if (BE(c)->core.emit_fp_add_asm) {
                BE(c)->core.emit_fp_add_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_FSUB:
            if (BE(c)->core.emit_fp_sub_asm) {
                BE(c)->core.emit_fp_sub_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_FMUL:
            if (BE(c)->core.emit_fp_mul_asm) {
                BE(c)->core.emit_fp_mul_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_FDIV:
            if (BE(c)->core.emit_fp_div_asm) {
                BE(c)->core.emit_fp_div_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_FMOV:
            if (BE(c)->core.emit_fp_mov_asm) {
                BE(c)->core.emit_fp_mov_asm(c, phys_dst, phys_src1, out);
            }
            return;

        case OP_CVTSI2SD:
            if (instr->imm == 1) {
                if (BE(c)->core.emit_fp_cvth2d_asm) BE(c)->core.emit_fp_cvth2d_asm(c, phys_dst, phys_src1, out);
                return;
            }
            if (BE(c)->core.emit_fp_cvtsf_asm) {
                BE(c)->core.emit_fp_cvtsf_asm(c, phys_dst, phys_src1, out);
            }
            return;

        case OP_CVTTSD2SI:
            if (instr->imm == 1) {
                if (BE(c)->core.emit_fp_cvtd2h_asm) BE(c)->core.emit_fp_cvtd2h_asm(c, phys_dst, phys_src1, out);
                return;
            }
            if (BE(c)->core.emit_fp_cvtsi_asm) {
                BE(c)->core.emit_fp_cvtsi_asm(c, phys_dst, phys_src1, out);
            }
            return;

        /* Atomics (Sprint 539): text twin of mc/atomic.c */
        case OP_ATOMIC_XADD: case OP_ATOMIC_OR: case OP_ATOMIC_AND:
        case OP_ATOMIC_XOR: case OP_ATOMIC_XCHG: case OP_ATOMIC_CMPXCHG:
        case OP_ATOMIC_CMPXCHG_BOOL: case OP_MFENCE: {
            if (BE(c)->core.emit_atomic_asm) {
                int expected = phys_src2;
                if (instr->op == OP_ATOMIC_CMPXCHG || instr->op == OP_ATOMIC_CMPXCHG_BOOL) {
                    uint32_t exp_t = (uint32_t)instr->imm64;
                    if (exp_t == TEMP_NONE) expected = BE(c)->fp_reg;
                    else if (regalloc_get_spill_slot_for_temp(&c->regalloc, (int)exp_t) >= 0)
                        expected = BE(c)->isa == ISA_X86_64 ? 0 :
                                   BE(c)->isa == ISA_AARCH64 ? 17 :
                                   BE(c)->isa == ISA_AARCH32 ? 8 : 29;
                    else expected = regalloc_get_reg_for_temp(&c->regalloc, (int)exp_t);
                }
                BE(c)->core.emit_atomic_asm(c, instr->op, phys_dst, phys_src1,
                                            expected, phys_src2,
                                            instr->imm ? instr->imm : 4, out);
            }
            return;
        }

        case OP_VLA_ALLOC:
            c->lowering.vla.cur_sp_slot_disp = instr->imm;
            if (BE(c)->core.emit_vla_alloc_asm) {
                BE(c)->core.emit_vla_alloc_asm(c, phys_dst, phys_src1, out);
            }
            return;

        case OP_PARAM_SAVE_INT:
            if (BE(c)->core.emit_param_save_int_asm) {
                BE(c)->core.emit_param_save_int_asm(c, (int)instr->imm, (int32_t)instr->imm64, out);
            }
            return;
        case OP_PARAM_SAVE_FP:
            if (BE(c)->core.emit_param_save_fp_asm) {
                BE(c)->core.emit_param_save_fp_asm(c, (int)instr->imm, (int32_t)instr->imm64, (int)instr->cond, out);
            }
            return;
        case OP_PARAM_LOAD: {
            bool is_fp = instr->cond != 0;
            int arg_idx = (int)instr->imm;
            if (is_fp) {
                if (arg_idx >= 0 && arg_idx < BE(c)->conv->fp_arg_reg_count) {
                    int src_reg = BE(c)->conv->fp_arg_regs[arg_idx];
                    if (phys_dst != src_reg && BE(c)->core.emit_fp_mov_asm) {
                        BE(c)->core.emit_fp_mov_asm(c, phys_dst, src_reg, out);
                    }
                }
            } else {
                if (arg_idx >= 0 && arg_idx < BE(c)->conv->int_arg_reg_count) {
                    int src_reg = BE(c)->conv->int_arg_regs[arg_idx];
                    if (phys_dst != src_reg && BE(c)->core.emit_mov_reg_asm) {
                        BE(c)->core.emit_mov_reg_asm(c, phys_dst, src_reg, out);
                    }
                }
            }
            return;
        }
        case OP_VARIADIC_SPILL:
            if (BE(c)->core.emit_variadic_spill_asm) {
                BE(c)->core.emit_variadic_spill_asm(c, (int)instr->imm, (int32_t)instr->imm64, out);
            }
            return;

        /* SIMD/Vector Operations - Scalar Single-Precision */
        case OP_VADDSS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vaddss_asm)) {
                BE(c)->simd128->emit_vaddss_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VSUBSS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vsubss_asm)) {
                BE(c)->simd128->emit_vsubss_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VMULSS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vmulss_asm)) {
                BE(c)->simd128->emit_vmulss_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VDIVSS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vdivss_asm)) {
                BE(c)->simd128->emit_vdivss_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VMOVSS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vmovss_asm)) {
                BE(c)->simd128->emit_vmovss_asm(c, phys_dst, phys_src1, out);
            }
            return;

        /* SIMD/Vector Operations - Scalar Double-Precision */
        case OP_VADDSD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vaddsd_asm)) {
                BE(c)->simd128->emit_vaddsd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VSUBSD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vsubsd_asm)) {
                BE(c)->simd128->emit_vsubsd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VMULSD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vmulsd_asm)) {
                BE(c)->simd128->emit_vmulsd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VDIVSD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vdivsd_asm)) {
                BE(c)->simd128->emit_vdivsd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VMOVSD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vmovsd_asm)) {
                BE(c)->simd128->emit_vmovsd_asm(c, phys_dst, phys_src1, out);
            }
            return;

        /* SIMD/Vector Operations - Packed Single-Precision */
        case OP_VADDPS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vaddps_asm)) {
                BE(c)->simd128->emit_vaddps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VSUBPS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vsubps_asm)) {
                BE(c)->simd128->emit_vsubps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VMULPS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vmulps_asm)) {
                BE(c)->simd128->emit_vmulps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VDIVPS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vdivps_asm)) {
                BE(c)->simd128->emit_vdivps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VMOVAPS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vmovaps_asm)) {
                BE(c)->simd128->emit_vmovaps_asm(c, phys_dst, phys_src1, out);
            }
            return;

        case OP_VANDPS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vandps_asm)) {
                BE(c)->simd128->emit_vandps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VORPS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vorps_asm)) {
                BE(c)->simd128->emit_vorps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VXORPS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vxorps_asm)) {
                BE(c)->simd128->emit_vxorps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VSHUFPS:
            if ((BE(c)->rvv && BE(c)->rvv->emit_vshufps_asm)) {
                BE(c)->rvv->emit_vshufps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            }
            return;

        /* SIMD/Vector Operations - Packed Double-Precision */
        case OP_VADDPD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vaddpd_asm)) {
                BE(c)->simd128->emit_vaddpd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VSUBPD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vsubpd_asm)) {
                BE(c)->simd128->emit_vsubpd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VMULPD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vmulpd_asm)) {
                BE(c)->simd128->emit_vmulpd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VDIVPD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vdivpd_asm)) {
                BE(c)->simd128->emit_vdivpd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        /* SIMD/Vector Operations - Packed Integer */
        case OP_VPADDB:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vpaddb_asm)) {
                BE(c)->simd128->emit_vpaddb_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VPSUBB:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vpsubb_asm)) {
                BE(c)->simd128->emit_vpsubb_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VPADDW:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vpaddw_asm)) {
                BE(c)->simd128->emit_vpaddw_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VPSUBW:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vpsubw_asm)) {
                BE(c)->simd128->emit_vpsubw_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VPMULLW:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vpmullw_asm)) {
                BE(c)->simd128->emit_vpmullw_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VPADDD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vpaddd_asm)) {
                BE(c)->simd128->emit_vpaddd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VPSUBD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vpsubd_asm)) {
                BE(c)->simd128->emit_vpsubd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VPMULLD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vpmulld_asm)) {
                BE(c)->simd128->emit_vpmulld_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_VMOVAPD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vmovapd_asm)) {
                BE(c)->simd128->emit_vmovapd_asm(c, phys_dst, phys_src1, out);
            }
            return;

        /* SIMD/Vector Memory Operations */
        case OP_VLOAD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vload_asm)) {
                BE(c)->simd128->emit_vload_asm(c, phys_dst, phys_src1, instr->imm, out);
            }
            return;

        case OP_VLOADSS: {
            const char *dst_name = BE(c)->core.get_vec_reg_name(phys_dst);
            const char *addr_name = BE(c)->core.get_hw_reg_name(phys_src1);
            if (c->tgt.isa == ISA_AARCH64) {
                if (instr->imm != 0) fprintf(out, "\tldr\ts%s, [%s, #%d]\n", dst_name + 1, addr_name, instr->imm);
                else fprintf(out, "\tldr\ts%s, [%s]\n", dst_name + 1, addr_name);
                /* widen into the 64-bit double lane (FP model) */
                fprintf(out, "\tfcvt\td%s, s%s\n", dst_name + 1, dst_name + 1);
            } else if (c->tgt.isa == ISA_AARCH32) {
                if (instr->imm != 0) fprintf(out, "\tvldr\ts%d, [%s, #%d]\n", phys_dst * 2, addr_name, instr->imm);
                else fprintf(out, "\tvldr\ts%d, [%s]\n", phys_dst * 2, addr_name);
                fprintf(out, "\tvcvt.f64.f32\td%d, s%d\n", phys_dst, phys_dst * 2);
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                const char *fp_name = (phys_dst >= 0 && phys_dst < 32) ? BE(c)->regs->fp_regs[phys_dst] : "fa0";
                fprintf(out, "\tflw\t%s, %d(%s)\n", fp_name, instr->imm, addr_name);
                fprintf(out, "\tfcvt.d.s\t%s, %s\n", fp_name, fp_name);  /* widen (FP model) */
            } else {
                /* movss + cvtss2sd: 4-byte float memory -> 64-bit double
                 * register (matches the MC emitter's widening) */
                fprintf(out, "\tmovss\t%d(%%%s),%%%s\n", instr->imm, addr_name, dst_name);
                fprintf(out, "\tcvtss2sd\t%%%s,%%%s\n", dst_name, dst_name);
            }
            return;
        }

        case OP_VLOADSD: {
            const char *dst_name = BE(c)->core.get_vec_reg_name(phys_dst);
            const char *addr_name = BE(c)->core.get_hw_reg_name(phys_src1);
            if (c->tgt.isa == ISA_AARCH64) {
                if (instr->imm != 0) fprintf(out, "\tldr\td%s, [%s, #%d]\n", dst_name + 1, addr_name, instr->imm);
                else fprintf(out, "\tldr\td%s, [%s]\n", dst_name + 1, addr_name);
            } else if (c->tgt.isa == ISA_AARCH32) {
                if (instr->imm != 0) fprintf(out, "\tvldr\td%d, [%s, #%d]\n", phys_dst, addr_name, instr->imm);
                else fprintf(out, "\tvldr\td%d, [%s]\n", phys_dst, addr_name);
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                const char *fp_name = (phys_dst >= 0 && phys_dst < 32) ? BE(c)->regs->fp_regs[phys_dst] : "fa0";
                fprintf(out, "\tfld\t%s, %d(%s)\n", fp_name, instr->imm, addr_name);
            } else if (c->tgt.isa == ISA_X86_64 && instr->temp_src2 != TEMP_NONE) {
                fprintf(out, "\tmovsd\t(%%%s,%%%s%s),%%%s\n", addr_name, BE(c)->core.get_hw_reg_name(phys_src2), instr->imm64 == 3 ? ",8" : "", dst_name);
            } else fprintf(out, "\tmovsd\t%d(%%%s),%%%s\n", instr->imm, addr_name, dst_name);
            return;
        }

        case OP_VSTORE:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vstore_asm)) {
                BE(c)->simd128->emit_vstore_asm(c, phys_src2, phys_src1, instr->imm, out);
            }
            return;

        /* SIMD 256-bit AVX Operations */
        case OP_V256_LOAD:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_load_asm)) {
                BE(c)->simd256->emit_v256_load_asm(c, phys_dst, phys_src1, instr->imm, out);
            }
            return;

        case OP_V256_STORE:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_store_asm)) {
                BE(c)->simd256->emit_v256_store_asm(c, phys_src2, phys_src1, instr->imm, out);
            }
            return;

        case OP_V256_ADDPS:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_addps_asm)) {
                BE(c)->simd256->emit_v256_addps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V256_SUBPS:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_subps_asm)) {
                BE(c)->simd256->emit_v256_subps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V256_MULPS:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_mulps_asm)) {
                BE(c)->simd256->emit_v256_mulps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V256_DIVPS:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_divps_asm)) {
                BE(c)->simd256->emit_v256_divps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V256_ADDPD:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_addpd_asm)) {
                BE(c)->simd256->emit_v256_addpd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V256_SUBPD:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_subpd_asm)) {
                BE(c)->simd256->emit_v256_subpd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V256_MULPD:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_mulpd_asm)) {
                BE(c)->simd256->emit_v256_mulpd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V256_DIVPD:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_divpd_asm)) {
                BE(c)->simd256->emit_v256_divpd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V256_ANDPS:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_andps_asm)) {
                BE(c)->simd256->emit_v256_andps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V256_VORPS:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_vorps_asm)) {
                BE(c)->simd256->emit_v256_vorps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V256_VXORPS:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_vxorps_asm)) {
                BE(c)->simd256->emit_v256_vxorps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V256_ZEROUPPER:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_zeroupper_asm)) {
                BE(c)->simd256->emit_v256_zeroupper_asm(c, out);
            }
            return;

        case OP_V256_PADDB:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_paddb_asm)) BE(c)->simd256->emit_v256_paddb_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_V256_PSUBB:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_psubb_asm)) BE(c)->simd256->emit_v256_psubb_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_V256_PADDW:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_paddw_asm)) BE(c)->simd256->emit_v256_paddw_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_V256_PSUBW:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_psubw_asm)) BE(c)->simd256->emit_v256_psubw_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_V256_PMULLW:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_pmullw_asm)) BE(c)->simd256->emit_v256_pmullw_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_V256_PADDD:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_paddd_asm)) BE(c)->simd256->emit_v256_paddd_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_V256_PSUBD:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_psubd_asm)) BE(c)->simd256->emit_v256_psubd_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_V256_PMULLD:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_pmulld_asm)) BE(c)->simd256->emit_v256_pmulld_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_V256_PADDQ:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_paddq_asm)) BE(c)->simd256->emit_v256_paddq_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_V256_PSUBQ:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_psubq_asm)) BE(c)->simd256->emit_v256_psubq_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_V256_PAND:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_pand_asm)) BE(c)->simd256->emit_v256_pand_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_V256_POR:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_por_asm)) BE(c)->simd256->emit_v256_por_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_V256_PXOR:
            if ((BE(c)->simd256 && BE(c)->simd256->emit_v256_pxor_asm)) BE(c)->simd256->emit_v256_pxor_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;

        /* AVX-512 512-bit vector assembly emission */
        case OP_V512_LOAD:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_load_asm)) {
                BE(c)->avx512->emit_v512_load_asm(c, phys_dst, phys_src1, instr->imm, out);
            }
            return;

        case OP_V512_STORE:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_store_asm)) {
                BE(c)->avx512->emit_v512_store_asm(c, phys_src2, phys_src1, instr->imm, out);
            }
            return;

        case OP_V512_ADDPS:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_addps_asm)) {
                BE(c)->avx512->emit_v512_addps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V512_SUBPS:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_subps_asm)) {
                BE(c)->avx512->emit_v512_subps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V512_MULPS:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_mulps_asm)) {
                BE(c)->avx512->emit_v512_mulps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V512_DIVPS:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_divps_asm)) {
                BE(c)->avx512->emit_v512_divps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V512_ADDPD:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_addpd_asm)) {
                BE(c)->avx512->emit_v512_addpd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V512_SUBPD:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_subpd_asm)) {
                BE(c)->avx512->emit_v512_subpd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V512_MULPD:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_mulpd_asm)) {
                BE(c)->avx512->emit_v512_mulpd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V512_DIVPD:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_divpd_asm)) {
                BE(c)->avx512->emit_v512_divpd_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V512_ANDPS:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_andps_asm)) {
                BE(c)->avx512->emit_v512_andps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V512_VORPS:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_vorps_asm)) {
                BE(c)->avx512->emit_v512_vorps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_V512_VXORPS:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_vxorps_asm)) {
                BE(c)->avx512->emit_v512_vxorps_asm(c, phys_dst, phys_src1, phys_src2, out);
            }
            return;

        case OP_KMOVW_TO_K1:
            if (instr->imm != 0 && (BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k1_wide_asm)) {
                BE(c)->avx512->emit_kmov_to_k1_wide_asm(c, phys_src1, (int)instr->imm, out);
            } else if ((BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k1_asm)) {
                BE(c)->avx512->emit_kmov_to_k1_asm(c, phys_src1, out);
            }
            return;

        case OP_KMOVW_FROM_K1:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_kmov_from_k1_asm)) {
                BE(c)->avx512->emit_kmov_from_k1_asm(c, phys_dst, out);
            }
            return;

        case OP_KMOVW_TO_K:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_kmov_to_k_asm)) {
                BE(c)->avx512->emit_kmov_to_k_asm(c, (int)(instr->imm & 7), phys_src1, out);
            }
            return;

        case OP_KMOVW_FROM_K:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_kmov_from_k_asm)) {
                BE(c)->avx512->emit_kmov_from_k_asm(c, phys_dst, (int)(instr->imm & 7), out);
            }
            return;

        case OP_KMOVW_KK:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_kmov_kk_asm)) {
                BE(c)->avx512->emit_kmov_kk_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), out);
            }
            return;

        case OP_KANDW:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_kand_asm)) {
                BE(c)->avx512->emit_kand_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7), out);
            }
            return;

        case OP_KORW:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_kor_asm)) {
                BE(c)->avx512->emit_kor_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7), out);
            }
            return;

        case OP_KXORW:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_kxor_asm)) {
                BE(c)->avx512->emit_kxor_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 7), out);
            }
            return;

        case OP_KNOTW:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_knot_asm)) {
                BE(c)->avx512->emit_knot_asm(c, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), out);
            }
            return;

        case OP_KORTESTW:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_kortest_asm)) {
                BE(c)->avx512->emit_kortest_asm(c, phys_dst, (int)(instr->imm & 7), (int)((instr->imm >> 4) & 7), (int)((instr->imm >> 8) & 3), out);
            }
            return;

        case OP_V512_BLENDPS:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_blendps_asm)) {
                BE(c)->avx512->emit_v512_blendps_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, out);
            }
            return;

        case OP_V512_BLENDPD:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_blendpd_asm)) {
                BE(c)->avx512->emit_v512_blendpd_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, out);
            }
            return;

        case OP_V512_MASK_LOAD:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_load_asm)) {
                BE(c)->avx512->emit_v512_mask_load_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->cond, out);
            }
            return;

        case OP_V512_MASK_STORE:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_store_asm)) {
                BE(c)->avx512->emit_v512_mask_store_asm(c, phys_src2, phys_src1, instr->imm, (int)instr->cond, out);
            }
            return;

        case OP_V512_MASK_ADDPS:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_addps_asm)) {
                BE(c)->avx512->emit_v512_mask_addps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            }
            return;

        case OP_V512_MASK_SUBPS:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_subps_asm)) {
                BE(c)->avx512->emit_v512_mask_subps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            }
            return;

        case OP_V512_MASK_MULPS:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_mulps_asm)) {
                BE(c)->avx512->emit_v512_mask_mulps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            }
            return;

        case OP_V512_MASK_DIVPS:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_divps_asm)) {
                BE(c)->avx512->emit_v512_mask_divps_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            }
            return;

        case OP_V512_MASK_ADDPD:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_addpd_asm)) {
                BE(c)->avx512->emit_v512_mask_addpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            }
            return;

        case OP_V512_MASK_SUBPD:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_subpd_asm)) {
                BE(c)->avx512->emit_v512_mask_subpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            }
            return;

        case OP_V512_MASK_MULPD:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_mulpd_asm)) {
                BE(c)->avx512->emit_v512_mask_mulpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            }
            return;

        case OP_V512_MASK_DIVPD:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_mask_divpd_asm)) {
                BE(c)->avx512->emit_v512_mask_divpd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            }
            return;

        case OP_V512_CMP_MASK:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_cmp_mask_asm)) {
                BE(c)->avx512->emit_v512_cmp_mask_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->cond, out);
            }
            return;

#define LOWER_V512_ASM(OPCODE, FN) \
        case OPCODE: \
            if ((BE(c)->avx512 && BE(c)->avx512->emit_##FN##_asm)) { \
                BE(c)->avx512->emit_##FN##_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, out); \
            } \
            return;

        LOWER_V512_ASM(OP_V512_PADDD, v512_paddd)
        LOWER_V512_ASM(OP_V512_PSUBD, v512_psubd)
        LOWER_V512_ASM(OP_V512_PMULLD, v512_pmulld)
        LOWER_V512_ASM(OP_V512_PADDQ, v512_paddq)
        LOWER_V512_ASM(OP_V512_PSUBQ, v512_psubq)
        LOWER_V512_ASM(OP_V512_PMULLQ, v512_pmullq)
        LOWER_V512_ASM(OP_V512_PANDD, v512_pandd)
        LOWER_V512_ASM(OP_V512_PORD, v512_pord)
        LOWER_V512_ASM(OP_V512_PXORD, v512_pxord)
        LOWER_V512_ASM(OP_V512_PANDND, v512_pandnd)
        LOWER_V512_ASM(OP_V512_PADDB, v512_paddb)
        LOWER_V512_ASM(OP_V512_PSUBB, v512_psubb)
        LOWER_V512_ASM(OP_V512_PADDW, v512_paddw)
        LOWER_V512_ASM(OP_V512_PSUBW, v512_psubw)
        LOWER_V512_ASM(OP_V512_PMULLW, v512_pmullw)
        LOWER_V512_ASM(OP_V512_PMINSD, v512_pminsd)
        LOWER_V512_ASM(OP_V512_PMAXSD, v512_pmaxsd)
        LOWER_V512_ASM(OP_V512_PMINUD, v512_pminud)
        LOWER_V512_ASM(OP_V512_PMAXUD, v512_pmaxud)
        LOWER_V512_ASM(OP_V512_PERMD, v512_permd)
        LOWER_V512_ASM(OP_V512_PERMPS, v512_permps)
        LOWER_V512_ASM(OP_V512_MINPS, v512_minps)
        LOWER_V512_ASM(OP_V512_MAXPS, v512_maxps)
        LOWER_V512_ASM(OP_V512_MINPD, v512_minpd)
        LOWER_V512_ASM(OP_V512_MAXPD, v512_maxpd)
        LOWER_V512_ASM(OP_V512_PMINSQ, v512_pminsq)
        LOWER_V512_ASM(OP_V512_PMAXSQ, v512_pmaxsq)
        LOWER_V512_ASM(OP_V512_PMINUQ, v512_pminuq)
        LOWER_V512_ASM(OP_V512_PMAXUQ, v512_pmaxuq)
        LOWER_V512_ASM(OP_V512_PSLLVD, v512_psllvd)
        LOWER_V512_ASM(OP_V512_PSRLVD, v512_psrlvd)
        LOWER_V512_ASM(OP_V512_PSRAVD, v512_psravd)
        LOWER_V512_ASM(OP_V512_PSLLVQ, v512_psllvq)
        LOWER_V512_ASM(OP_V512_PSRLVQ, v512_psrlvq)
        LOWER_V512_ASM(OP_V512_PSRAVQ, v512_psravq)
        LOWER_V512_ASM(OP_V512_CVTNE2PS2BF16, v512_cvtne2ps2bf16)
        LOWER_V512_ASM(OP_V512_DPBF16PS, v512_dpbf16ps)
        LOWER_V512_ASM(OP_V512_FMADD231PH, v512_fmadd231ph)
        LOWER_V512_ASM(OP_V512_COMIEQSH, v512_comieqsh)
        LOWER_V512_ASM(OP_V512_COMILTSH, v512_comiltsh)
        LOWER_V512_ASM(OP_V512_COMILESH, v512_comilesh)
        LOWER_V512_ASM(OP_V512_COMIGTSH, v512_comigtsh)
        LOWER_V512_ASM(OP_V512_COMIGESH, v512_comigesh)
        LOWER_V512_ASM(OP_V512_COMINEQSH, v512_comineqsh)
        LOWER_V512_ASM(OP_V512_CVTSI2SH, v512_cvtsi2sh)
        LOWER_V512_ASM(OP_V512_CVTSI642SH, v512_cvtsi642sh)
        LOWER_V512_ASM(OP_V512_CVTSH2SI, v512_cvtsh2si)
        LOWER_V512_ASM(OP_V512_CVTSH2SI64, v512_cvtsh2si64)
        LOWER_V512_ASM(OP_V512_CVTTSH2SI, v512_cvttsh2si)
        LOWER_V512_ASM(OP_V512_CVTTSH2SI64, v512_cvttsh2si64)
        LOWER_V512_ASM(OP_V512_ADDSH, v512_addsh)
        LOWER_V512_ASM(OP_V512_SUBSH, v512_subsh)
        LOWER_V512_ASM(OP_V512_MULSH, v512_mulsh)
        LOWER_V512_ASM(OP_V512_DIVSH, v512_divsh)
        LOWER_V512_ASM(OP_V512_MINSH, v512_minsh)
        LOWER_V512_ASM(OP_V512_MAXSH, v512_maxsh)
        LOWER_V512_ASM(OP_V512_SQRTSH, v512_sqrtsh)
        LOWER_V512_ASM(OP_V512_CVTSS2SH, v512_cvtss2sh)
        LOWER_V512_ASM(OP_V512_CVTSH2SS, v512_cvtsh2ss)
        LOWER_V512_ASM(OP_V512_CVTSD2SH, v512_cvtsd2sh)
        LOWER_V512_ASM(OP_V512_CVTSH2SD, v512_cvtsh2sd)
        LOWER_V512_ASM(OP_V512_FMADD132SH, v512_fmadd132sh)
        LOWER_V512_ASM(OP_V512_FMSUB132SH, v512_fmsub132sh)
        LOWER_V512_ASM(OP_V512_FNMADD132SH, v512_fnmadd132sh)
        LOWER_V512_ASM(OP_V512_FNMSUB132SH, v512_fnmsub132sh)
        LOWER_V512_ASM(OP_V512_FMADDCPH, v512_fmaddcph)
        LOWER_V512_ASM(OP_V512_FCMADDCPH, v512_fcmaddcph)
        LOWER_V512_ASM(OP_V512_MULCPH, v512_mulcph)
        LOWER_V512_ASM(OP_V512_CMULCPH, v512_cmulcph)
        LOWER_V512_ASM(OP_V512_MAXPH, v512_maxph)
        LOWER_V512_ASM(OP_V512_MINPH, v512_minph)
        LOWER_V512_ASM(OP_V512_DIVPH, v512_divph)
        LOWER_V512_ASM(OP_V512_MULPH, v512_mulph)
        LOWER_V512_ASM(OP_V512_SUBPH, v512_subph)
        LOWER_V512_ASM(OP_V512_ADDPH, v512_addph)
        LOWER_V512_ASM(OP_V512_PERMI2B, v512_permi2b)
        LOWER_V512_ASM(OP_V512_PERMT2B, v512_permt2b)
        LOWER_V512_ASM(OP_V512_MULTISHIFTQB, v512_multishiftqb)
        LOWER_V512_ASM(OP_V512_PERMB, v512_permb)
        LOWER_V512_ASM(OP_V512_DPWSSDS, v512_dpwssds)
        LOWER_V512_ASM(OP_V512_DPWSSD, v512_dpwssd)
        LOWER_V512_ASM(OP_V512_DPBUSDS, v512_dpbusds)
        LOWER_V512_ASM(OP_V512_DPBUSD, v512_dpbusd)
        LOWER_V512_ASM(OP_V512_MADD52LO, v512_madd52lo)
#undef LOWER_V512_ASM
#define LOWER_V512_UNOP_ASM(OPCODE, FN) \
        case OPCODE: \
            if ((BE(c)->avx512 && BE(c)->avx512->emit_##FN##_asm)) { \
                BE(c)->avx512->emit_##FN##_asm(c, phys_dst, phys_src1, (int)instr->cond, out); \
            } \
            return;

        LOWER_V512_UNOP_ASM(OP_V512_CONFLICTD, v512_conflictd)
        LOWER_V512_UNOP_ASM(OP_V512_CONFLICTQ, v512_conflictq)
        LOWER_V512_UNOP_ASM(OP_V512_CVTDQ2PS, v512_cvtdq2ps)
        LOWER_V512_UNOP_ASM(OP_V512_CVTPS2DQ, v512_cvtps2dq)
        LOWER_V512_UNOP_ASM(OP_V512_CVTTPS2DQ, v512_cvttps2dq)
        LOWER_V512_UNOP_ASM(OP_V512_SQRTPS, v512_sqrtps)
        LOWER_V512_UNOP_ASM(OP_V512_SQRTPD, v512_sqrtpd)
        LOWER_V512_UNOP_ASM(OP_V512_PABSD, v512_pabsd)
        LOWER_V512_UNOP_ASM(OP_V512_PABSQ, v512_pabsq)
        LOWER_V512_UNOP_ASM(OP_V512_CVTNEPS2BF16, v512_cvtneps2bf16)
        LOWER_V512_UNOP_ASM(OP_V512_SQRTPH, v512_sqrtph)
        LOWER_V512_UNOP_ASM(OP_V512_CVTPS2PHX, v512_cvtps2phx)
        LOWER_V512_UNOP_ASM(OP_V512_CVTPH2PSX, v512_cvtph2psx)
        LOWER_V512_UNOP_ASM(OP_V512_CVTW2PH, v512_cvtw2ph)
        LOWER_V512_UNOP_ASM(OP_V512_CVTPH2W, v512_cvtph2w)
        LOWER_V512_UNOP_ASM(OP_V512_CVTTPH2W, v512_cvttph2w)
        LOWER_V512_UNOP_ASM(OP_V512_POPCNTQ, v512_popcntq)
        LOWER_V512_UNOP_ASM(OP_V512_POPCNTD, v512_popcntd)
        LOWER_V512_UNOP_ASM(OP_V512_COMPRESSW, v512_compressw)
        LOWER_V512_UNOP_ASM(OP_V512_COMPRESSB, v512_compressb)
        LOWER_V512_UNOP_ASM(OP_V512_EXPANDW, v512_expandw)
        LOWER_V512_UNOP_ASM(OP_V512_EXPANDB, v512_expandb)
        LOWER_V512_UNOP_ASM(OP_V512_EXPANDD, v512_expandd)
        LOWER_V512_UNOP_ASM(OP_V512_EXPANDQ, v512_expandq)
        LOWER_V512_UNOP_ASM(OP_V512_COMPRESSD, v512_compressd)
        LOWER_V512_UNOP_ASM(OP_V512_COMPRESSQ, v512_compressq)
#undef LOWER_V512_UNOP_ASM

        case OP_V512_GATHERDPS:
        case OP_V512_PGATHERDD:
        case OP_V512_GATHERQPD:
        case OP_V512_PGATHERQQ: {
            int op_type = 0;
            if (instr->op == OP_V512_PGATHERDD) op_type = 1;
            else if (instr->op == OP_V512_GATHERQPD) op_type = 2;
            else if (instr->op == OP_V512_PGATHERQQ) op_type = 3;
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_gather_asm)) {
                BE(c)->avx512->emit_v512_gather_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, out);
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
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_scatter_asm)) {
                BE(c)->avx512->emit_v512_scatter_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, out);
            }
            break;
        }

        case OP_V512_BROADCASTSS:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_broadcastss_asm)) BE(c)->avx512->emit_v512_broadcastss_asm(c, phys_dst, phys_src1, out);
            break;
        case OP_V512_BROADCASTSD:
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_broadcastsd_asm)) BE(c)->avx512->emit_v512_broadcastsd_asm(c, phys_dst, phys_src1, out);
            break;
        case OP_V512_ADDPS_ROUND: case OP_V512_SUBPS_ROUND: case OP_V512_MULPS_ROUND: case OP_V512_DIVPS_ROUND: {
            int op_type = (instr->op == OP_V512_SUBPS_ROUND) ? 1 : ((instr->op == OP_V512_MULPS_ROUND) ? 2 : ((instr->op == OP_V512_DIVPS_ROUND) ? 3 : 0));
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_round_ps_asm)) BE(c)->avx512->emit_v512_round_ps_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, out);
            break;
        }
        case OP_V512_ADDPD_ROUND: case OP_V512_SUBPD_ROUND: case OP_V512_MULPD_ROUND: case OP_V512_DIVPD_ROUND: {
            int op_type = (instr->op == OP_V512_SUBPD_ROUND) ? 1 : ((instr->op == OP_V512_MULPD_ROUND) ? 2 : ((instr->op == OP_V512_DIVPD_ROUND) ? 3 : 0));
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_round_pd_asm)) BE(c)->avx512->emit_v512_round_pd_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, op_type, out);
            break;
        }
        case OP_V512_ADDPS_BCAST: case OP_V512_SUBPS_BCAST: case OP_V512_MULPS_BCAST: case OP_V512_DIVPS_BCAST: {
            int op_type = (instr->op == OP_V512_SUBPS_BCAST) ? 1 : ((instr->op == OP_V512_MULPS_BCAST) ? 2 : ((instr->op == OP_V512_DIVPS_BCAST) ? 3 : 0));
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_bcast_arith_asm)) BE(c)->avx512->emit_v512_bcast_arith_asm(c, phys_dst, phys_src1, phys_src2, 0, op_type, out);
            break;
        }
        case OP_V512_ADDPD_BCAST: case OP_V512_SUBPD_BCAST: case OP_V512_MULPD_BCAST: case OP_V512_DIVPD_BCAST: {
            int op_type = (instr->op == OP_V512_SUBPD_BCAST) ? 1 : ((instr->op == OP_V512_MULPD_BCAST) ? 2 : ((instr->op == OP_V512_DIVPD_BCAST) ? 3 : 0));
            if ((BE(c)->avx512 && BE(c)->avx512->emit_v512_bcast_arith_asm)) BE(c)->avx512->emit_v512_bcast_arith_asm(c, phys_dst, phys_src1, phys_src2, 1, op_type, out);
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
            if ((BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_arith_asm)) {
                BE(c)->avx512->emit_vl_mask_arith_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, is_double, op_type, vl, out);
            }
            break;
        }

        case OP_V128_MASK_PINT: case OP_V256_MASK_PINT: {
            int vl = (instr->op == OP_V256_MASK_PINT) ? 1 : 0;
            int alu = (int)(instr->imm & 0xF);
            int iesz = (instr->imm & 0x40) ? 1 : (instr->imm & 0x80) ? 2 : (instr->imm & 0x10) ? 8 : 4;
            if ((BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_int_asm)) {
                BE(c)->avx512->emit_vl_mask_int_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, alu, iesz, vl, out);
            }
            break;
        }

        case OP_V128_CMP_MASK: case OP_V256_CMP_MASK: {
            int vl = (instr->op == OP_V256_CMP_MASK) ? 1 : 0;
            if ((BE(c)->avx512 && BE(c)->avx512->emit_vl_cmp_mask_asm)) {
                BE(c)->avx512->emit_vl_cmp_mask_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, (int)instr->cond, vl, out);
            }
            break;
        }

        case OP_V128_BLEND: case OP_V256_BLEND: {
            int vl = (instr->op == OP_V256_BLEND) ? 1 : 0;
            if ((BE(c)->avx512 && BE(c)->avx512->emit_vl_blend_asm)) {
                BE(c)->avx512->emit_vl_blend_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, vl, out);
            }
            break;
        }

        case OP_V128_MASK_LOAD: case OP_V256_MASK_LOAD: {
            int vl = (instr->op == OP_V256_MASK_LOAD) ? 1 : 0;
            if ((BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_load_asm)) {
                BE(c)->avx512->emit_vl_mask_load_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->cond, vl, out);
            }
            break;
        }

        case OP_V128_MASK_STORE: case OP_V256_MASK_STORE: {
            int vl = (instr->op == OP_V256_MASK_STORE) ? 1 : 0;
            if ((BE(c)->avx512 && BE(c)->avx512->emit_vl_mask_store_asm)) {
                BE(c)->avx512->emit_vl_mask_store_asm(c, phys_src2, phys_src1, instr->imm, (int)instr->cond, vl, out);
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
            if ((BE(c)->avx512 && BE(c)->avx512->emit_vl_bcast_arith_asm)) {
                BE(c)->avx512->emit_vl_bcast_arith_asm(c, phys_dst, phys_src1, phys_src2, is_double, op_type, vl, out);
            }
            break;
        }

        /* ARM SVE Scalable Vector Extension (Sprint 203) */
        case OP_SVE_PTRUE:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_ptrue_asm)) BE(c)->sve->emit_sve_ptrue_asm(c, instr->cond & 0xF, instr->imm, (int)instr->imm64, out);
            return;
        case OP_SVE_PFALSE:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_pfalse_asm)) BE(c)->sve->emit_sve_pfalse_asm(c, instr->cond & 0xF, out);
            return;
        case OP_SVE_WHILELT:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_whilelt_asm)) BE(c)->sve->emit_sve_whilelt_asm(c, instr->cond & 0xF, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 0xFF), phys_src1, phys_src2, out);
            return;
        case OP_SVE_CNT:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_cnt_asm)) { BE(c)->sve->emit_sve_cnt_asm(c, phys_dst, instr->imm, (int)instr->imm64, out); } return;
        case OP_SVE_LD1: if (BE(c)->sve && BE(c)->sve->emit_sve_ld1_asm) BE(c)->sve->emit_sve_ld1_asm(c, phys_dst, instr->cond & 7, phys_src1, 0, instr->imm, out); return;
        case OP_SVE_ST1: if (BE(c)->sve && BE(c)->sve->emit_sve_st1_asm) BE(c)->sve->emit_sve_st1_asm(c, phys_src2, instr->cond & 7, phys_src1, 0, instr->imm, out); return;
        case OP_SVE_LD1_WIDEN: if (BE(c)->sve && BE(c)->sve->emit_sve_ld1_widen_asm) BE(c)->sve->emit_sve_ld1_widen_asm(c, phys_dst, instr->cond & 7, phys_src1, (int)instr->imm64, out); return;
        case OP_SVE_ST1_NARROW: if (BE(c)->sve && BE(c)->sve->emit_sve_st1_narrow_asm) BE(c)->sve->emit_sve_st1_narrow_asm(c, phys_src2, instr->cond & 7, phys_src1, (int)instr->imm64, out); return;
        case OP_SVE_PSTORE: case OP_SVE_PLOAD:
            zc_sve_pred_mem_emit(c, instr, phys_src1, out);
            return;
        case OP_SVE_ADD:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_add_asm)) { BE(c)->sve->emit_sve_add_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, out); } return;
        case OP_SVE_SUB:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_sub_asm)) BE(c)->sve->emit_sve_sub_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, out);
            return;
        case OP_SVE_MUL:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_mul_asm)) BE(c)->sve->emit_sve_mul_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, out);
            return;
        case OP_SVE_DIV:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_div_asm)) BE(c)->sve->emit_sve_div_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, out);
            return;
        case OP_SVE_AND:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_and_asm)) BE(c)->sve->emit_sve_and_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)((instr->imm64 >> 1) & 1), out);
            return;
        case OP_SVE_ORR:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_orr_asm)) BE(c)->sve->emit_sve_orr_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)((instr->imm64 >> 1) & 1), out);
            return;
        case OP_SVE_EOR:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_eor_asm)) BE(c)->sve->emit_sve_eor_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)((instr->imm64 >> 1) & 1), out);
            return;
        case OP_SVE_CMP:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_cmp_asm)) BE(c)->sve->emit_sve_cmp_asm(c, (instr->cond >> 4) & 0xF, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 1), (int)((instr->imm64 >> 9) & 1), out);
            return;
        case OP_SVE_ADDV:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_addv_asm)) BE(c)->sve->emit_sve_addv_asm(c, phys_dst, instr->cond & 7, phys_src1, instr->imm, (int)instr->imm64, (instr->cond >> 4) & 1, out);
            return;
        case OP_SVE_QADD:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_qadd_asm)) BE(c)->sve->emit_sve_qadd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            return;
        case OP_SVE_QSUB:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_qsub_asm)) BE(c)->sve->emit_sve_qsub_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            return;
        case OP_SVE_BIC:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_bic_asm)) BE(c)->sve->emit_sve_bic_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)((instr->imm64 >> 1) & 1), out);
            return;
        case OP_SVE_SEL:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_sel_asm)) BE(c)->sve->emit_sve_sel_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, out);
            return;
        case OP_SVE_SMAXV: case OP_SVE_SMINV: case OP_SVE_UMAXV:
        case OP_SVE_UMINV: case OP_SVE_FMAXV: case OP_SVE_FMINV: {
            int kind = (instr->op == OP_SVE_SMAXV) ? 0 : (instr->op == OP_SVE_SMINV) ? 1 :
                       (instr->op == OP_SVE_UMAXV) ? 2 : (instr->op == OP_SVE_UMINV) ? 3 :
                       (instr->op == OP_SVE_FMAXV) ? 4 : 5;
            if ((BE(c)->sve && BE(c)->sve->emit_sve_red_asm)) BE(c)->sve->emit_sve_red_asm(c, phys_dst, instr->cond & 7, phys_src1, instr->imm, kind, out);
            return;
        }
        case OP_SVE_SHIFT:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_shift_asm)) BE(c)->sve->emit_sve_shift_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, out);
            return;
        case OP_SVE_MINMAX:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_minmax_asm)) BE(c)->sve->emit_sve_minmax_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, out);
            return;
        case OP_SVE_MLA:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_mla_asm)) BE(c)->sve->emit_sve_mla_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, out);
            return;
        case OP_SVE_UNARY:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_unary_asm)) BE(c)->sve->emit_sve_unary_asm(c, phys_dst, instr->cond & 7, phys_src1, instr->imm, (int)instr->imm64, out);
            return;
        case OP_SVE_MULH:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_mulh_asm)) BE(c)->sve->emit_sve_mulh_asm(c, phys_dst, instr->cond & 7, phys_src1, phys_src2, instr->imm, (int)instr->imm64, out);
            return;
        case OP_SVE_DUP: if (BE(c)->sve && BE(c)->sve->emit_sve_dup_asm) BE(c)->sve->emit_sve_dup_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, out); break;
        case OP_SVE_REV:
            if ((BE(c)->sve && BE(c)->sve->emit_sve_rev_asm)) BE(c)->sve->emit_sve_rev_asm(c, phys_dst, phys_src1, instr->imm, out);
            return;

        /* RISC-V Vector Extension (RVV 1.0 - Sprint 204) */
        case OP_RVV_VSETVLI:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vsetvli_asm)) BE(c)->rvv->emit_rvv_vsetvli_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, out);
            return;
        case OP_RVV_VLE: if (BE(c)->rvv && BE(c)->rvv->emit_rvv_vle_asm) BE(c)->rvv->emit_rvv_vle_asm(c, phys_dst, phys_src1, instr->imm, out); return;
        case OP_RVV_VSE: if (BE(c)->rvv && BE(c)->rvv->emit_rvv_vse_asm) BE(c)->rvv->emit_rvv_vse_asm(c, phys_src2, phys_src1, instr->imm, out); return;
        case OP_RVV_VLE_WIDEN: if (BE(c)->rvv && BE(c)->rvv->emit_rvv_vle_widen_asm) BE(c)->rvv->emit_rvv_vle_widen_asm(c, phys_dst, phys_src1, (int)instr->imm64, out); return;
        case OP_RVV_VSE_NARROW: if (BE(c)->rvv && BE(c)->rvv->emit_rvv_vse_narrow_asm) BE(c)->rvv->emit_rvv_vse_narrow_asm(c, phys_src2, phys_src1, (int)instr->imm64, out); return;
        case OP_RVV_VLSE:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vlse_asm)) BE(c)->rvv->emit_rvv_vlse_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            return;
        case OP_RVV_VSSE:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vsse_asm)) BE(c)->rvv->emit_rvv_vsse_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            return;
        case OP_RVV_VLUXEI:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vluxei_asm)) BE(c)->rvv->emit_rvv_vluxei_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            return;
        case OP_RVV_VSUXEI:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vsuxei_asm)) BE(c)->rvv->emit_rvv_vsuxei_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            return;
        case OP_RVV_VADD:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vadd_asm)) BE(c)->rvv->emit_rvv_vadd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, out);
            return;
        case OP_RVV_VSUB:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vsub_asm)) BE(c)->rvv->emit_rvv_vsub_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, out);
            return;
        case OP_RVV_VMUL:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vmul_asm)) BE(c)->rvv->emit_rvv_vmul_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, out);
            return;
        case OP_RVV_VDIV: if (BE(c)->rvv && BE(c)->rvv->emit_rvv_vdiv_asm) BE(c)->rvv->emit_rvv_vdiv_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, out); return;
        case OP_RVV_VREM: if (BE(c)->rvv && BE(c)->rvv->emit_rvv_vrem_asm) BE(c)->rvv->emit_rvv_vrem_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, out); return;
        case OP_RVV_VAND:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vand_asm)) BE(c)->rvv->emit_rvv_vand_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_RVV_VOR:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vor_asm)) BE(c)->rvv->emit_rvv_vor_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_RVV_VXOR:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vxor_asm)) BE(c)->rvv->emit_rvv_vxor_asm(c, phys_dst, phys_src1, phys_src2, out);
            return;
        case OP_RVV_VCMP:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vcmp_asm)) BE(c)->rvv->emit_rvv_vcmp_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)(instr->imm64 & 0xFF), (int)((instr->imm64 >> 8) & 1), out);
            return;
        case OP_RVV_VREDSUM:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vredsum_asm)) BE(c)->rvv->emit_rvv_vredsum_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, (int)instr->imm64, out);
            return;
        case OP_RVV_VMV_V_X:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vmv_v_x_asm)) BE(c)->rvv->emit_rvv_vmv_v_x_asm(c, phys_dst, phys_src1, instr->imm, out);
            return;
        case OP_RVV_VFMV_V_F:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vfmv_v_f_asm)) BE(c)->rvv->emit_rvv_vfmv_v_f_asm(c, phys_dst, phys_src1, instr->imm, out);
            return;
        case OP_RVV_VMV_X_S:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vmv_x_s_asm)) BE(c)->rvv->emit_rvv_vmv_x_s_asm(c, phys_dst, phys_src1, instr->imm, out);
            return;
        case OP_RVV_VFMV_F_S:
            if ((BE(c)->rvv && BE(c)->rvv->emit_rvv_vfmv_f_s_asm)) BE(c)->rvv->emit_rvv_vfmv_f_s_asm(c, phys_dst, phys_src1, instr->imm, out);
            return;

        /* Advanced SIMD Vector Reductions (Sprint 210) */
        case OP_V128_HADD:
            if (zc_sve_hadd_emit(c, instr, phys_dst, phys_src1, out)) {} else if ((BE(c)->simd128 && BE(c)->simd128->emit_v128_hadd_asm)) BE(c)->simd128->emit_v128_hadd_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, out);
            return;
        case OP_V128_HMIN:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_v128_hmin_asm)) BE(c)->simd128->emit_v128_hmin_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, out);
            return;
        case OP_V128_HMAX:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_v128_hmax_asm)) BE(c)->simd128->emit_v128_hmax_asm(c, phys_dst, phys_src1, instr->imm, (int)instr->imm64, out);
            return;
        case OP_V128_LOAD_STRIDED:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_v128_load_strided_asm)) BE(c)->simd128->emit_v128_load_strided_asm(c, phys_dst, phys_src1, (int)instr->imm, (int)instr->imm64, out);
            return;
        case OP_V128_STORE_STRIDED: if (BE(c)->simd128 && BE(c)->simd128->emit_v128_store_strided_asm) BE(c)->simd128->emit_v128_store_strided_asm(c, phys_src2, phys_src1, (int)instr->imm, (int)instr->imm64, out); return;
        case OP_V128_LOAD_WIDEN: if (BE(c)->simd128 && BE(c)->simd128->emit_v128_load_widen_asm) BE(c)->simd128->emit_v128_load_widen_asm(c, phys_dst, phys_src1, (int)instr->imm, (int)instr->imm64, out); return;
        case OP_V128_STORE_NARROW: if (BE(c)->simd128 && BE(c)->simd128->emit_v128_store_narrow_asm) BE(c)->simd128->emit_v128_store_narrow_asm(c, phys_src2, phys_src1, (int)instr->imm, (int)instr->imm64, out); return;
        case OP_V128_GATHER:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_v128_gather_asm)) BE(c)->simd128->emit_v128_gather_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, out);
            return;
        case OP_V128_SCATTER:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_v128_scatter_asm)) BE(c)->simd128->emit_v128_scatter_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, out);
            return;
        case OP_V128_CMP:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_v128_cmp_asm)) {
                BE(c)->simd128->emit_v128_cmp_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->cond, (int)instr->imm, (int)instr->imm64, out);
            }
            return;
        case OP_V128_SELECT: {
            int phys_mask = (instr->imm64 == TEMP_NONE) ? BE(c)->fp_reg : asm_get_phys_reg(&c->regalloc, (uint32_t)instr->imm64);
            int spill_mask = regalloc_get_spill_slot_for_temp(&c->regalloc, (uint32_t)instr->imm64);
            if (spill_mask >= 0) {
                int32_t slot_off = c->regalloc.spill_base_offset + (spill_mask + 1) * 8;
                /* Mask temp is VEC class: 16-byte home, see src1 reload. */
                if ((BE(c)->simd128 && BE(c)->simd128->emit_vload_asm)) {
                    BE(c)->simd128->emit_vload_asm(c, BE(c)->fp_scratch_reg2, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -(slot_off + 8)), out);
                }
                phys_mask = BE(c)->fp_scratch_reg2;
            }
            if ((BE(c)->simd128 && BE(c)->simd128->emit_v128_select_asm)) BE(c)->simd128->emit_v128_select_asm(c, phys_dst, phys_src1, phys_src2, phys_mask, (int)instr->imm, out);
            return;
        }
        case OP_V128_MULHI: if ((BE(c)->simd128 && BE(c)->simd128->emit_v128_mulhi_asm)) BE(c)->simd128->emit_v128_mulhi_asm(c, phys_dst, phys_src1, phys_src2, (int)instr->imm, out); return;
        case OP_V128_SHR_IMM: if ((BE(c)->simd128 && BE(c)->simd128->emit_v128_shr_imm_asm)) BE(c)->simd128->emit_v128_shr_imm_asm(c, phys_dst, phys_src1, (int)instr->imm & 31, ((int)instr->imm >> 8) & 1, out); return;
        case OP_VSTORESS: {
            const char *val_name = BE(c)->core.get_vec_reg_name(phys_src2);
            const char *addr_name = BE(c)->core.get_hw_reg_name(phys_src1);
            /* FP model: the register holds a 64-bit double. Narrow into the
             * FP scratch (outside the XMM pool, so the source survives) and
             * store 4 bytes - mirrors x86_emit_vstoress in the MC path. A bare
             * movss would store the low half of the double (0 for 1.5). */
            if (c->tgt.isa == ISA_AARCH64) {
                int s = BE(c)->fp_scratch_reg1;
                fprintf(out, "\tfcvt\ts%d, d%s\n", s, val_name + 1);
                if (instr->imm != 0) fprintf(out, "\tstr\ts%d, [%s, #%d]\n", s, addr_name, instr->imm);
                else fprintf(out, "\tstr\ts%d, [%s]\n", s, addr_name);
            } else if (c->tgt.isa == ISA_AARCH32) {
                fprintf(out, "\tvcvt.f32.f64\ts30, d%d\n", phys_src2);
                if (instr->imm != 0) fprintf(out, "\tvstr\ts30, [%s, #%d]\n", addr_name, instr->imm);
                else fprintf(out, "\tvstr\ts30, [%s]\n", addr_name);
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                const char *fp_name = (phys_src2 >= 0 && phys_src2 < 32) ? BE(c)->regs->fp_regs[phys_src2] : "fa0";
                int s = BE(c)->fp_scratch_reg1;
                const char *s_name = (s >= 0 && s < 32) ? BE(c)->regs->fp_regs[s] : "ft7";
                fprintf(out, "\tfcvt.s.d\t%s, %s\n", s_name, fp_name);
                fprintf(out, "\tfsw\t%s, %d(%s)\n", s_name, instr->imm, addr_name);
            } else {
                const char *s_name = BE(c)->core.get_vec_reg_name(BE(c)->fp_scratch_reg1);
                fprintf(out, "\tcvtsd2ss\t%%%s,%%%s\n", val_name, s_name);
                fprintf(out, "\tmovss\t%%%s,%d(%%%s)\n", s_name, instr->imm, addr_name);
            }
            return;
        }

        case OP_VSTORESD: {
            const char *val_name = BE(c)->core.get_vec_reg_name(phys_src2);
            const char *addr_name = BE(c)->core.get_hw_reg_name(phys_src1);
            if (c->tgt.isa == ISA_AARCH64) {
                if (instr->imm != 0) fprintf(out, "\tstr\td%s, [%s, #%d]\n", val_name + 1, addr_name, instr->imm);
                else fprintf(out, "\tstr\td%s, [%s]\n", val_name + 1, addr_name);
            } else if (c->tgt.isa == ISA_AARCH32) {
                if (instr->imm != 0) fprintf(out, "\tvstr\td%d, [%s, #%d]\n", phys_src2, addr_name, instr->imm);
                else fprintf(out, "\tvstr\td%d, [%s]\n", phys_src2, addr_name);
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                const char *fp_name = (phys_src2 >= 0 && phys_src2 < 32) ? BE(c)->regs->fp_regs[phys_src2] : "fa0";
                fprintf(out, "\tfsd\t%s, %d(%s)\n", fp_name, instr->imm, addr_name);
            } else {
                fprintf(out, "\tmovsd\t%%%s,%d(%%%s)\n", val_name, instr->imm, addr_name);
            }
            return;
        }

        /* Sprint 115m: raw 4-byte ABI-float access - the register's low 32
         * bits ARE the float pattern (no widen/narrow through the
         * double-width scalar model). Used at external call boundaries. */
        case OP_VLOADSS_RAW: {
            const char *dst_name = BE(c)->core.get_vec_reg_name(phys_dst);
            const char *addr_name = BE(c)->core.get_hw_reg_name(phys_src1);
            if (c->tgt.isa == ISA_AARCH64) {
                if (instr->imm != 0) fprintf(out, "\tldr\ts%s, [%s, #%d]\n", dst_name + 1, addr_name, instr->imm);
                else fprintf(out, "\tldr\ts%s, [%s]\n", dst_name + 1, addr_name);
            } else if (c->tgt.isa == ISA_AARCH32) {
                if (instr->imm != 0) fprintf(out, "\tvldr\ts%d, [%s, #%d]\n", phys_dst * 2, addr_name, instr->imm);
                else fprintf(out, "\tvldr\ts%d, [%s]\n", phys_dst * 2, addr_name);
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                const char *fp_name = (phys_dst >= 0 && phys_dst < 32) ? BE(c)->regs->fp_regs[phys_dst] : "fa0";
                fprintf(out, "\tflw\t%s, %d(%s)\n", fp_name, instr->imm, addr_name);
            } else {
                fprintf(out, "\tmovss\t%d(%%%s),%%%s\n", instr->imm, addr_name, dst_name);
            }
            return;
        }

        case OP_VSTORESS_RAW: {
            const char *val_name = BE(c)->core.get_vec_reg_name(phys_src2);
            const char *addr_name = BE(c)->core.get_hw_reg_name(phys_src1);
            if (c->tgt.isa == ISA_AARCH64) {
                if (instr->imm != 0) fprintf(out, "\tstr\ts%s, [%s, #%d]\n", val_name + 1, addr_name, instr->imm);
                else fprintf(out, "\tstr\ts%s, [%s]\n", val_name + 1, addr_name);
            } else if (c->tgt.isa == ISA_AARCH32) {
                if (instr->imm != 0) fprintf(out, "\tvstr\ts%d, [%s, #%d]\n", phys_src2 * 2, addr_name, instr->imm);
                else fprintf(out, "\tvstr\ts%d, [%s]\n", phys_src2 * 2, addr_name);
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                const char *fp_name = (phys_src2 >= 0 && phys_src2 < 32) ? BE(c)->regs->fp_regs[phys_src2] : "fa0";
                fprintf(out, "\tfsw\t%s, %d(%s)\n", fp_name, instr->imm, addr_name);
            } else {
                fprintf(out, "\tmovss\t%%%s,%d(%%%s)\n", val_name, instr->imm, addr_name);
            }
            return;
        }

        case OP_CVTTSD2SS: {
            /* Model double -> ABI float (in-register narrow). */
            const char *dst_name = BE(c)->core.get_vec_reg_name(phys_dst);
            const char *src_name = BE(c)->core.get_vec_reg_name(phys_src1);
            if (c->tgt.isa == ISA_AARCH64) {
                fprintf(out, "\tfcvt\ts%s, d%s\n", dst_name + 1, src_name + 1);
            } else if (c->tgt.isa == ISA_AARCH32) {
                fprintf(out, "\tvcvt.f32.f64\ts%d, d%d\n", phys_dst * 2, phys_src1);
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                const char *d = (phys_dst >= 0 && phys_dst < 32) ? BE(c)->regs->fp_regs[phys_dst] : "ft8";
                const char *s = (phys_src1 >= 0 && phys_src1 < 32) ? BE(c)->regs->fp_regs[phys_src1] : "fa0";
                fprintf(out, "\tfcvt.s.d\t%s, %s\n", d, s);
            } else {
                fprintf(out, "\tcvtsd2ss\t%%%s,%%%s\n", src_name, dst_name);
            }
            return;
        }

        case OP_FMOV_IMM: {
            size_t rodata_offset = (size_t)instr->imm64;
            const char *dst_name = BE(c)->core.get_vec_reg_name(phys_dst);
            if (c->tgt.isa == ISA_AARCH64) {
                /* 8-byte double in rodata - load the d-lane, not s */
                fprintf(out, "\tadrp\tx9, .Lrodata+%zu\n", rodata_offset);
                fprintf(out, "\tldr\td%s, [x9, :lo12:.Lrodata+%zu]\n", dst_name + 1, rodata_offset);
            } else if (c->tgt.isa == ISA_AARCH32) {
                fprintf(out, "\tmovw\tr12, #:lower16:.Lrodata+%zu\n", rodata_offset);
                fprintf(out, "\tmovt\tr12, #:upper16:.Lrodata+%zu\n", rodata_offset);
                fprintf(out, "\tvldr\td%d, [r12]\n", phys_dst);
            } else if (c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) {
                /* 8-byte double in rodata - fld, not flw.
                 * Plain-label load (binutils 2.41 mangles sym+offset on RV). */
                const char *fp_name = (phys_dst >= 0 && phys_dst < 32) ? BE(c)->regs->fp_regs[phys_dst] : "fa0";
                if (rodata_offset == 0) {
                    fprintf(out, "\tlla\tt0, .Lrodata\n");
                } else if (rodata_offset <= 2047) {
                    fprintf(out, "\tlla\tt0, .Lrodata\n");
                    fprintf(out, "\taddi\tt0, t0, %zu\n", rodata_offset);
                } else {
                    fprintf(out, "\tlla\tt0, .Lrodata\n");
                    fprintf(out, "\tli\tt1, %zu\n", rodata_offset);
                    fprintf(out, "\tadd\tt0, t0, t1\n");
                }
                fprintf(out, "\tfld\t%s, 0(t0)\n", fp_name);
            } else {
                /* rodata holds 8-byte double bit patterns (64-bit double FP
                 * model) - movsd, not movss. */
                fprintf(out, "\tmovsd\t.Lrodata+%zu(%%rip),%%%s\n", rodata_offset, dst_name);
            }
            return;
        }


        /* SIMD/Vector Conversions */
        case OP_VCVT_SI2SS:
            if ((BE(c)->rvv && BE(c)->rvv->emit_vcvt_si2ss_asm)) {
                BE(c)->rvv->emit_vcvt_si2ss_asm(c, phys_dst, phys_src1, out);
            }
            return;

        case OP_VCVT_SS2SI:
            if ((BE(c)->rvv && BE(c)->rvv->emit_vcvt_ss2si_asm)) {
                BE(c)->rvv->emit_vcvt_ss2si_asm(c, phys_dst, phys_src1, out);
            }
            return;

        /* Scalar single<->double conversions (GNU vector per-lane lowering) */
        case OP_CVTSS2SD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_cvtss2sd_asm)) {
                BE(c)->simd128->emit_cvtss2sd_asm(c, phys_dst, phys_src1, out);
            }
            return;

        case OP_CVTSD2SS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_cvtsd2ss_asm)) {
                BE(c)->simd128->emit_cvtsd2ss_asm(c, phys_dst, phys_src1, out);
            }
            return;

        /* SIMD/Vector Comparison */
        case OP_VCMPSS:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vcmpss_asm)) {
                BE(c)->simd128->emit_vcmpss_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            }
            return;

        case OP_VCMPSD:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vcmpsd_asm)) {
                BE(c)->simd128->emit_vcmpsd_asm(c, phys_dst, phys_src1, phys_src2, instr->imm, out);
            }
            return;

        /* GNU __int128 (Sprint 109): 128-bit ops on a (lo,hi) GPR128 pair.
         * phys_dst/phys_src1/phys_src2 are the low halves and g128_*hi the
         * high halves, both spill-aware (see asm_emit_instruction). */
        case OP_ADD128:
            if ((BE(c)->int128 && BE(c)->int128->emit_add128_asm)) BE(c)->int128->emit_add128_asm(c, phys_dst, g128_dhi, phys_src1, g128_s1hi, phys_src2, g128_s2hi, out);
            return;
        case OP_SUB128:
            if ((BE(c)->int128 && BE(c)->int128->emit_sub128_asm)) BE(c)->int128->emit_sub128_asm(c, phys_dst, g128_dhi, phys_src1, g128_s1hi, phys_src2, g128_s2hi, out);
            return;
        case OP_MUL128:
            if ((BE(c)->int128 && BE(c)->int128->emit_mul128_asm)) BE(c)->int128->emit_mul128_asm(c, phys_dst, g128_dhi, phys_src1, g128_s1hi, phys_src2, g128_s2hi, out);
            return;
        case OP_AND128:
            if ((BE(c)->int128 && BE(c)->int128->emit_and128_asm)) BE(c)->int128->emit_and128_asm(c, phys_dst, g128_dhi, phys_src1, g128_s1hi, phys_src2, g128_s2hi, out);
            return;
        case OP_OR128:
            if ((BE(c)->int128 && BE(c)->int128->emit_or128_asm)) BE(c)->int128->emit_or128_asm(c, phys_dst, g128_dhi, phys_src1, g128_s1hi, phys_src2, g128_s2hi, out);
            return;
        case OP_XOR128:
            if ((BE(c)->int128 && BE(c)->int128->emit_xor128_asm)) BE(c)->int128->emit_xor128_asm(c, phys_dst, g128_dhi, phys_src1, g128_s1hi, phys_src2, g128_s2hi, out);
            return;
        case OP_NOT128:
            if ((BE(c)->int128 && BE(c)->int128->emit_not128_asm)) BE(c)->int128->emit_not128_asm(c, phys_dst, g128_dhi, phys_src1, g128_s1hi, out);
            return;
        case OP_NEG128:
            if ((BE(c)->int128 && BE(c)->int128->emit_neg128_asm)) BE(c)->int128->emit_neg128_asm(c, phys_dst, g128_dhi, phys_src1, g128_s1hi, out);
            return;
        case OP_MOV128:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_mov128_asm)) BE(c)->simd128->emit_mov128_asm(c, phys_dst, g128_dhi, phys_src1, g128_s1hi, out);
            return;
        case OP_MOV128_IMM:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_mov128_imm_asm)) BE(c)->simd128->emit_mov128_imm_asm(c, phys_dst, g128_dhi, instr->imm64, out);
            return;
        case OP_LOAD128:
            if ((BE(c)->int128 && BE(c)->int128->emit_load128_asm)) BE(c)->int128->emit_load128_asm(c, phys_dst, g128_dhi, phys_src1, 0, out);
            return;
        case OP_STORE128:
            if ((BE(c)->int128 && BE(c)->int128->emit_store128_asm)) BE(c)->int128->emit_store128_asm(c, phys_src1, g128_s1hi, phys_src2, 0, out);
            return;
        case OP_ZEXT64_128:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_zext64_128_asm)) BE(c)->simd128->emit_zext64_128_asm(c, phys_dst, g128_dhi, phys_src1, out);
            return;
        case OP_SEXT64_128:
            if ((BE(c)->simd128 && BE(c)->simd128->emit_sext64_128_asm)) BE(c)->simd128->emit_sext64_128_asm(c, phys_dst, g128_dhi, phys_src1, out);
            return;
        case OP_TRUNC128_64:
            if ((BE(c)->int128 && BE(c)->int128->emit_trunc128_64_asm)) BE(c)->int128->emit_trunc128_64_asm(c, phys_dst, phys_src1, out);
            return;
        case OP_LO128:
            if (BE(c)->core.emit_mov_reg_asm) BE(c)->core.emit_mov_reg_asm(c, phys_dst, phys_src1, out);  /* dest = src1.lo */
            return;
        case OP_HI128:
            if (BE(c)->core.emit_mov_reg_asm) BE(c)->core.emit_mov_reg_asm(c, phys_dst, g128_s1hi, out);  /* dest = src1.hi */
            return;
        case OP_MK128:
            if (BE(c)->core.emit_mov_reg_asm) {
                BE(c)->core.emit_mov_reg_asm(c, phys_dst, phys_src1, out);  /* dest.lo = src1 */
                BE(c)->core.emit_mov_reg_asm(c, g128_dhi, phys_src2, out);  /* dest.hi = src2 */
            }
            return;

        /* --- Sprint 170 (rv32 i64): 64-bit (lo,hi) pair ops --- */
        case OP_ADD64:
            if ((BE(c)->int128 && BE(c)->int128->emit_add64_asm)) BE(c)->int128->emit_add64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi, out);
            return;
        case OP_SUB64:
            if ((BE(c)->int128 && BE(c)->int128->emit_sub64_asm)) BE(c)->int128->emit_sub64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi, out);
            return;
        case OP_MUL64:
            if ((BE(c)->int128 && BE(c)->int128->emit_mul64_asm)) BE(c)->int128->emit_mul64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi, out);
            return;
        case OP_AND64:
            if ((BE(c)->int128 && BE(c)->int128->emit_and64_asm)) BE(c)->int128->emit_and64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi, out);
            return;
        case OP_OR64:
            if ((BE(c)->int128 && BE(c)->int128->emit_or64_asm)) BE(c)->int128->emit_or64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi, out);
            return;
        case OP_XOR64:
            if ((BE(c)->int128 && BE(c)->int128->emit_xor64_asm)) BE(c)->int128->emit_xor64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi, out);
            return;
        case OP_NOT64:
            if ((BE(c)->int128 && BE(c)->int128->emit_not64_asm)) BE(c)->int128->emit_not64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, out);
            return;
        case OP_NEG64:
            if ((BE(c)->int128 && BE(c)->int128->emit_neg64_asm)) BE(c)->int128->emit_neg64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, out);
            return;
        case OP_SHL64:
            if ((BE(c)->int128 && BE(c)->int128->emit_shl64_asm)) BE(c)->int128->emit_shl64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, out);
            return;
        case OP_SHR64:
            if ((BE(c)->int128 && BE(c)->int128->emit_shr64_asm)) BE(c)->int128->emit_shr64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, out);
            return;
        case OP_SAR64:
            if ((BE(c)->int128 && BE(c)->int128->emit_sar64_asm)) BE(c)->int128->emit_sar64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, out);
            return;
        case OP_CMP64:
            /* RISC-V: record the operand pairs for flag re-materialization.
             * Also clear cmp_is_64 on every other flag producer handled
             * below/above; the consumer emitters read c->lowering. */
            if ((BE(c)->int128 && BE(c)->int128->emit_cmp64_asm)) BE(c)->int128->emit_cmp64_asm(c, phys_src1, g64_s1hi, phys_src2, g64_s2hi, out);
            return;
        case OP_MOV64:
            if ((BE(c)->int128 && BE(c)->int128->emit_mov64_asm)) BE(c)->int128->emit_mov64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, out);
            return;
        case OP_LOAD64:
            if ((BE(c)->int128 && BE(c)->int128->emit_load64_asm)) BE(c)->int128->emit_load64_asm(c, phys_dst, g64_dhi, phys_src1, 0, out);
            return;
        case OP_STORE64:
            if ((BE(c)->int128 && BE(c)->int128->emit_store64_asm)) BE(c)->int128->emit_store64_asm(c, phys_src1, g64_s1hi, phys_src2, 0, out);
            return;
        case OP_ZEXT32_64:
            if ((BE(c)->int128 && BE(c)->int128->emit_zext32_64_asm)) BE(c)->int128->emit_zext32_64_asm(c, phys_dst, g64_dhi, phys_src1, out);
            return;
        case OP_SEXT32_64:
            if ((BE(c)->int128 && BE(c)->int128->emit_sext32_64_asm)) BE(c)->int128->emit_sext32_64_asm(c, phys_dst, g64_dhi, phys_src1, out);
            return;
        case OP_TRUNC64_32:
            if ((BE(c)->int128 && BE(c)->int128->emit_trunc64_32_asm)) BE(c)->int128->emit_trunc64_32_asm(c, phys_dst, phys_src1, g64_s1hi, out);
            return;
        case OP_HI64:
            BE(c)->core.emit_mov_reg_asm(c, phys_dst, g64_s1hi, out);
            return;
        case OP_MK64:
            BE(c)->core.emit_mov_reg_asm(c, phys_dst, phys_src1, out);
            BE(c)->core.emit_mov_reg_asm(c, g64_dhi, phys_src2, out);
            return;
        case OP_MOV64_IMM:
            if ((BE(c)->int128 && BE(c)->int128->emit_mov64_imm_asm)) BE(c)->int128->emit_mov64_imm_asm(c, phys_dst, g64_dhi, instr->imm64, out);
            return;
        case OP_DIV64:
            if ((BE(c)->int128 && BE(c)->int128->emit_div64_asm)) BE(c)->int128->emit_div64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi, out);
            return;
        case OP_MOD64:
            if ((BE(c)->int128 && BE(c)->int128->emit_mod64_asm)) BE(c)->int128->emit_mod64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi, out);
            return;
        case OP_UDIV64:
            if ((BE(c)->int128 && BE(c)->int128->emit_udiv64_asm)) BE(c)->int128->emit_udiv64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi, out);
            return;
        case OP_UMOD64:
            if ((BE(c)->int128 && BE(c)->int128->emit_umod64_asm)) BE(c)->int128->emit_umod64_asm(c, phys_dst, g64_dhi, phys_src1, g64_s1hi, phys_src2, g64_s2hi, out);
            return;

        default:
            /* Unknown opcode - emit comment */
            fprintf(out, "\t# UNKNOWN: %s\n", ir_opcode_name(instr->op));
            return;
    }
}

/* Emit a single IR instruction as assembly */
static void asm_emit_instruction_with_spill(ZeroCCCompiler *c, const Instr *instr, size_t idx,
                                            size_t func_idx, ZcAdjacentSpill *written) {
    ZcAdjacentSpill previous = *written;
    written->valid = false;
    FILE *out = c->asm_st.out ? c->asm_st.out : stdout;

    /* Skip DEAD, NOP, and in-stream argument/label payload pseudo-instructions */
    if (instr->op == OP_DEAD || instr->op == OP_NOP ||
        instr->op == OP_CALL_ARG || instr->op == OP_CALL_FPSLOT ||
        instr->op == OP_CALL_RANGE || instr->op == OP_ASM_ARG ||
        instr->op == OP_ASM_LABEL) {
        return;
    }

    /* Sprint 135: GNU inline asm - the backend interpolates the operand
     * specifiers into the template and writes the text. Handled before
     * phys-reg/spill resolution (operands are resolved inside the helper). */
    if (instr->op == OP_ASM) {
        if (BE(c)->core.emit_inline_asm_asm) {
            BE(c)->core.emit_inline_asm_asm(c, idx, out);
        } else {
            fprintf(out, "\t# inline asm (not supported on this backend)\n");
        }
        return;
    }

    /* Skip EPILOGUE - handled separately */
    if (instr->op == OP_EPILOGUE) {
        return;
    }

    /* Skip CALLEE_SAVE_STORES/LOADS - handled in prologue/epilogue */
    if (instr->op == OP_CALLEE_SAVE_STORES || instr->op == OP_CALLEE_SAVE_LOADS) {
        return;
    }

    int phys_dst = instr->temp_dest== TEMP_NONE ? BE(c)->fp_reg : asm_get_phys_reg(&c->regalloc, instr->temp_dest);
    int phys_src1 = instr->temp_src1== TEMP_NONE ? BE(c)->fp_reg : asm_get_phys_reg(&c->regalloc, instr->temp_src1);
    int phys_src2 = instr->temp_src2== TEMP_NONE ? BE(c)->fp_reg : asm_get_phys_reg(&c->regalloc, instr->temp_src2);

    /* Check for spilled temps that need reloading / storing */
    int32_t spill_base_offset = c->regalloc.spill_base_offset;
    int spill_src1 = (instr->op == OP_CALL || instr->op == OP_SYSCALL || instr->op == OP_CLONE) ? -1 : regalloc_get_spill_slot_for_temp(&c->regalloc, instr->temp_src1);
    int spill_src2 = (instr->op == OP_CALL || instr->op == OP_SYSCALL || instr->op == OP_CLONE) ? -1 : regalloc_get_spill_slot_for_temp(&c->regalloc, instr->temp_src2);
    int spill_dst  = (instr->op == OP_CALL || instr->op == OP_SYSCALL || instr->op == OP_CLONE) ? -1 : regalloc_get_spill_slot_for_temp(&c->regalloc, instr->temp_dest);

    /* Sprint 574: 128-bit CAS, mirrors lowering/mc/mc.c. */
    if (instr->op == OP_ATOMIC_CMPXCHG && instr->imm == 16 &&
        BE(c)->core.emit_atomic_cmpxchg128_asm) {
        uint32_t exp_t = (uint32_t)instr->imm64;
        int spill_exp = exp_t == TEMP_NONE ? -1
            : regalloc_get_spill_slot_for_temp(&c->regalloc, (int)exp_t);
        BE(c)->core.emit_atomic_cmpxchg128_asm(c,
            phys_dst, regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_dest),
            phys_src1,
            exp_t == TEMP_NONE ? BE(c)->fp_reg
                : regalloc_get_reg_for_temp(&c->regalloc, (int)exp_t),
            exp_t == TEMP_NONE ? BE(c)->fp_reg
                : regalloc_get_reg_hi_for_temp(&c->regalloc, (int)exp_t),
            phys_src2, regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_src2),
            spill_dst >= 0 ? zero_cc_frame_disp(c, -(spill_base_offset + (spill_dst + 1) * 8)) : INT32_MAX,
            spill_src1 >= 0 ? zero_cc_frame_disp(c, -(spill_base_offset + (spill_src1 + 1) * 8)) : INT32_MAX,
            spill_exp >= 0 ? zero_cc_frame_disp(c, -(spill_base_offset + (spill_exp + 1) * 8)) : INT32_MAX,
            spill_src2 >= 0 ? zero_cc_frame_disp(c, -(spill_base_offset + (spill_src2 + 1) * 8)) : INT32_MAX,
            out);
        return;
    }

    /* --- 128-bit (GPR128) spill handling (mirrors lowering/mc/mc.c) ---
     * A spilled REG_CLASS_GPR128 temp must reload BOTH halves (slot and
     * slot+8) into a reserved (lo,hi) scratch pair, and a spilled dst must
     * store BOTH halves back. The scratch pairs are reserved (excluded from
     * the 64-bit and GPR128 value pools) so they never hold a live value.
     * Assignment order: src1 -> pair0, src2 -> pair1, dst -> pair0 if free
     * else pair1, else reuse src1's pair in-place (the 128-bit emits
     * tolerate d==a aliasing). */
    bool op128 = (instr->op == OP_ADD128 || instr->op == OP_SUB128 ||
                  instr->op == OP_MUL128 || instr->op == OP_AND128 ||
                  instr->op == OP_OR128  || instr->op == OP_XOR128 ||
                  instr->op == OP_NOT128 || instr->op == OP_NEG128 ||
                  instr->op == OP_MOV128 || instr->op == OP_MOV128_IMM ||
                  instr->op == OP_ZEXT64_128 || instr->op == OP_SEXT64_128 ||
                  instr->op == OP_TRUNC128_64 ||
                  instr->op == OP_LO128 || instr->op == OP_HI128 ||
                  instr->op == OP_MK128 ||
                  instr->op == OP_SHL128 || instr->op == OP_SHR128 || instr->op == OP_SAR128 ||
                  instr->op == OP_CMP128 ||
                  instr->op == OP_LOAD128 || instr->op == OP_STORE128);
    /* Operand widths are decided by the op's semantics, not the temp's
     * allocated class: temp IDs are reused and the live-range class array is
     * last-write-wins, so a 64-bit operand (MK128 halves, cast sources, shift
     * counts, memory base pointers) can wear a stale REG_CLASS_GPR128.
     * Mirrors lowering/mc/mc.c. (Sprint 109.) */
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
    /* MUL128 with the dst AND both sources spilled: compute directly between
     * the spill slots (mirrors lowering/mc/mc.c). The register-form emit
     * writes d partway through the sequence, so d may not alias a source,
     * and on a single-scratch-pair ISA no pair remains for the third value. */
    if (instr->op == OP_MUL128 && d128_sp && s128_sp && s228_sp &&
        (BE(c)->int128 && BE(c)->int128->emit_mul128_spilled_asm)) {
        int32_t off_d = spill_base_offset + (spill_dst + 1) * 8;
        int32_t off_a = spill_base_offset + (spill_src1 + 1) * 8;
        int32_t off_b = spill_base_offset + (spill_src2 + 1) * 8;
        BE(c)->int128->emit_mul128_spilled_asm(c,
            zero_cc_frame_disp(c, -off_d), zero_cc_frame_disp(c, -off_d - 8),
            zero_cc_frame_disp(c, -off_a), zero_cc_frame_disp(c, -off_a - 8),
            zero_cc_frame_disp(c, -off_b), zero_cc_frame_disp(c, -off_b - 8), out);
        return;
    }
    /* The 5 two-step 128-bit emits are NOT d==b alias-safe. When BOTH the
     * dst and src2 are spilled on a 1-scratch-pair ISA, compute directly
     * between frame slots (mirrors lowering/mc/mc.c). */
    if ((instr->op == OP_ADD128 || instr->op == OP_SUB128 ||
         instr->op == OP_AND128 || instr->op == OP_OR128 ||
         instr->op == OP_XOR128) &&
        d128_sp && s228_sp && g128_np <= 1 &&
        (BE(c)->int128 && BE(c)->int128->emit_bin128_sp_asm)) {
        int32_t off_d = spill_base_offset + (spill_dst + 1) * 8;
        int32_t off_a = spill_base_offset + (spill_src1 + 1) * 8;
        int32_t off_b = spill_base_offset + (spill_src2 + 1) * 8;
        BE(c)->int128->emit_bin128_sp_asm(c, (int)instr->op,
            s128_sp ? 1 : 0,
            s128_sp ? (int)zero_cc_frame_disp(c, -off_a) : phys_src1,
            s128_sp ? (int)zero_cc_frame_disp(c, -off_a - 8)
                    : regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_src1),
            zero_cc_frame_disp(c, -off_b), zero_cc_frame_disp(c, -off_b - 8),
            zero_cc_frame_disp(c, -off_d), zero_cc_frame_disp(c, -off_d - 8), out);
        return;
    }
    /* STORE128 with both the 128-bit value and the 64-bit base spilled:
     * the generic base reload targets scratch_reg2, which on x86-64 (r11)
     * and RISC-V (t1) aliases a half of the GPR128 pair the value reloads
     * into. Stream instead (mirrors lowering/mc/mc.c, Sprint 109). */
    if (instr->op == OP_STORE128 && s128_sp && spill_src2 >= 0) {
        int32_t off_v = spill_base_offset + (spill_src1 + 1) * 8;
        int32_t off_b = spill_base_offset + (spill_src2 + 1) * 8;
        int base_r = BE(c)->scratch_reg2, tmp_r = BE(c)->scratch_reg1;
        BE(c)->core.emit_load_asm(c, base_r, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_b), out);
        BE(c)->core.emit_load_asm(c, tmp_r, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_v), out);
        BE(c)->core.emit_store_asm(c, tmp_r, base_r, 0, out);
        BE(c)->core.emit_load_asm(c, tmp_r, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_v - 8), out);
        BE(c)->core.emit_store_asm(c, tmp_r, base_r, 8, out);
        return;
    }
    /* MK128 with a spilled 128-bit dst: stream each half from its home
     * (register or slot) straight into the dst slots (mirrors MC). */
    if (instr->op == OP_MK128 && d128_sp) {
        int32_t off_d = spill_base_offset + (spill_dst + 1) * 8;
        int tmp = BE(c)->scratch_reg1;
        if (spill_src1 >= 0) {
            int32_t off_s1 = spill_base_offset + (spill_src1 + 1) * 8;
            BE(c)->core.emit_load_asm(c, tmp, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_s1), out);
        }
        BE(c)->core.emit_store_asm(c, spill_src1 >= 0 ? tmp : phys_src1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_d), out);
        if (spill_src2 >= 0) {
            int32_t off_s2 = spill_base_offset + (spill_src2 + 1) * 8;
            BE(c)->core.emit_load_asm(c, tmp, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_s2), out);
        }
        BE(c)->core.emit_store_asm(c, spill_src2 >= 0 ? tmp : phys_src2, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_d - 8), out);
        return;
    }
    /* MUL128 with a MIX of spilled/register operands on a 1-scratch-pair
     * ISA (Sprint 109, mirrors lowering/mc/mc.c): the pair logic below
     * cannot express these. Each operand keeps its natural home. */
    if (instr->op == OP_MUL128 && g128_np <= 1 &&
        (d128_sp || s128_sp || s228_sp) &&
        !(d128_sp && s128_sp && s228_sp) &&
        (BE(c)->int128 && BE(c)->int128->emit_mul128_mixed_asm)) {
        int32_t off_d = spill_base_offset + (spill_dst + 1) * 8;
        int32_t off_a = spill_base_offset + (spill_src1 + 1) * 8;
        int32_t off_b = spill_base_offset + (spill_src2 + 1) * 8;
        int d_lo = phys_dst, d_hi = regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_dest);
        int a_lo = phys_src1, a_hi = regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_src1);
        int b_lo = phys_src2, b_hi = regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_src2);
        BE(c)->int128->emit_mul128_mixed_asm(c,
            d128_sp ? 1 : 0,
            d128_sp ? (int)zero_cc_frame_disp(c, -off_d) : d_lo,
            d128_sp ? (int)zero_cc_frame_disp(c, -off_d - 8) : d_hi,
            s128_sp ? 1 : 0,
            s128_sp ? (int)zero_cc_frame_disp(c, -off_a) : a_lo,
            s128_sp ? (int)zero_cc_frame_disp(c, -off_a - 8) : a_hi,
            s228_sp ? 1 : 0,
            s228_sp ? (int)zero_cc_frame_disp(c, -off_b) : b_lo,
            s228_sp ? (int)zero_cc_frame_disp(c, -off_b - 8) : b_hi, out);
        return;
    }
    if (s128_sp && pair_s1 >= 0) {
        int32_t off = spill_base_offset + (spill_src1 + 1) * 8;
        if (BE(c)->core.emit_load_asm) {
            BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_lo[pair_s1], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off), out);
            BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_hi[pair_s1], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off - 8), out);
        }
        g128_s1lo = BE(c)->g128_scratch_lo[pair_s1];
        g128_s1hi = BE(c)->g128_scratch_hi[pair_s1];
    }
    if (s228_sp && pair_s2 >= 0) {
        int32_t off = spill_base_offset + (spill_src2 + 1) * 8;
        if (BE(c)->core.emit_load_asm) {
            BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_lo[pair_s2], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off), out);
            BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_hi[pair_s2], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off - 8), out);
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
         * (Mirrors lowering/mc/mc.c, Sprint 109.) */
        int32_t off = spill_base_offset + (spill_src2 + 1) * 8;
        if (spill_src1 < 0) {
            if (BE(c)->core.emit_load_asm) {
                BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_lo[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off), out);
                BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_hi[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off - 8), out);
            }
            g128_s2lo = BE(c)->g128_scratch_lo[0];
            g128_s2hi = BE(c)->g128_scratch_hi[0];
        } else {
            int dhi_r = regalloc_get_reg_hi_for_temp(&c->regalloc, instr->temp_dest);
            int32_t off_s1 = spill_base_offset + (spill_src1 + 1) * 8;
            BE(c)->core.emit_load_asm(c, phys_dst, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_s1), out);
            BE(c)->core.emit_load_asm(c, dhi_r, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_s1 - 8), out);
            g128_s1lo = phys_dst;
            g128_s1hi = dhi_r;
            BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_lo[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off), out);
            BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_hi[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off - 8), out);
            g128_s2lo = BE(c)->g128_scratch_lo[0];
            g128_s2hi = BE(c)->g128_scratch_hi[0];
        }
    } else if (s228_sp && !d128_sp && pair_s1 < 0 && spill_src1 < 0 && g128_np > 0) {
        /* 1-pair ISA fallback for the remaining ops (MUL128, CMP128):
         * reload src2 into pair0; safe when src1 is fully register-resident.
         * (Mirrors lowering/mc/mc.c.) */
        int32_t off = spill_base_offset + (spill_src2 + 1) * 8;
        if (BE(c)->core.emit_load_asm) {
            BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_lo[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off), out);
            BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_hi[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off - 8), out);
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

    /* --- 64-bit (GPR64) spill handling (Sprint 170 rv32 i64, mirrors MC) ---
     * Spilled pair operands reload into the reserved scratch pairs (lo at
     * slot*8, hi at slot*8+4 - ONE 8-byte slot), a spilled dst stores back
     * from its pair. A 64-bit shift count spilled while a pair scratch is in
     * use goes to scratch_reg1 (the generic src2 target is pair0's low half). */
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
    /* STORE64 with the 64-bit value AND the 32-bit base spilled: reload the
     * base to scratch_reg1 (the generic src2 target is pair0's low half) and
     * store straight from the value pair (mirrors MC). */
    if (instr->op == OP_STORE64 && s164_sp && spill_src2 >= 0) {
        int32_t off_v = spill_base_offset + (spill_src1 + 1) * 8;
        int32_t off_b = spill_base_offset + (spill_src2 + 1) * 8;
        int base_r = BE(c)->scratch_reg1, tmp_r = BE(c)->scratch_reg2;
        BE(c)->core.emit_load_asm(c, base_r, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_b), out);
        if (g64_np > 0 && BE(c)->g128_scratch_lo[0] != base_r && BE(c)->g128_scratch_hi[0] != base_r) {
            BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_lo[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_v), out);
            BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_hi[0], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_v + 4), out);
            BE(c)->core.emit_store_asm(c, BE(c)->g128_scratch_lo[0], base_r, 0, out);
            BE(c)->core.emit_store_asm(c, BE(c)->g128_scratch_hi[0], base_r, 4, out);
        } else {
            BE(c)->core.emit_load_asm(c, tmp_r, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_v), out);
            BE(c)->core.emit_store_asm(c, tmp_r, base_r, 0, out);
            BE(c)->core.emit_load_asm(c, tmp_r, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_v + 4), out);
            BE(c)->core.emit_store_asm(c, tmp_r, base_r, 4, out);
        }
        return;  /* result is in memory; nothing to store back */
    }
    if (instr->op == OP_MK64 && d64_sp) {
        int32_t off_d = spill_base_offset + (spill_dst + 1) * 8;
        int tmp = BE(c)->scratch_reg1;
        if (spill_src1 >= 0) {
            int32_t off_s1 = spill_base_offset + (spill_src1 + 1) * 8;
            BE(c)->core.emit_load_asm(c, tmp, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_s1), out);
        }
        BE(c)->core.emit_store_asm(c, spill_src1 >= 0 ? tmp : phys_src1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_d), out);
        if (spill_src2 >= 0) {
            int32_t off_s2 = spill_base_offset + (spill_src2 + 1) * 8;
            BE(c)->core.emit_load_asm(c, tmp, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_s2), out);
        }
        BE(c)->core.emit_store_asm(c, spill_src2 >= 0 ? tmp : phys_src2, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_d + 4), out);
        return;
    }
    if (s164_sp && p64_s1 >= 0) {
        int32_t off = spill_base_offset + (spill_src1 + 1) * 8;
        if (BE(c)->core.emit_load_asm) {
            BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_lo[p64_s1], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off), out);
            BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_hi[p64_s1], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off + 4), out);
        }
        g64_s1lo = BE(c)->g128_scratch_lo[p64_s1];
        g64_s1hi = BE(c)->g128_scratch_hi[p64_s1];
    }
    if (s264_sp && p64_s2 >= 0) {
        int32_t off = spill_base_offset + (spill_src2 + 1) * 8;
        if (BE(c)->core.emit_load_asm) {
            BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_lo[p64_s2], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off), out);
            BE(c)->core.emit_load_asm(c, BE(c)->g128_scratch_hi[p64_s2], zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off + 4), out);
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
        if (BE(c)->core.emit_load_asm) {
            BE(c)->core.emit_load_asm(c, cnt_reg, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off), out);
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
            if (BE(c)->core.emit_load_asm) {
                BE(c)->core.emit_load_asm(c, BE(c)->scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_dst), out);
            }
            g64_dlo = BE(c)->scratch_reg1;
            phys_dst = g64_dlo;
        } else if (instr->imm == ZC_OVF_OP_DIV_ZERO || instr->imm == ZC_OVF_OP_REM_ZERO) {
            g64_dlo = BE(c)->g128_scratch_lo[0];
            g64_dhi = BE(c)->g128_scratch_hi[0];
            if (BE(c)->core.emit_load_asm) {
                BE(c)->core.emit_load_asm(c, g64_dlo, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_dst), out);
                BE(c)->core.emit_load_asm(c, g64_dhi, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_dst + 4), out);
            }
            phys_dst = g64_dlo;
        } else {
            if (BE(c)->core.emit_load_asm) {
                BE(c)->core.emit_load_asm(c, BE(c)->scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -off_dst + 4), out);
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
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vload_asm)) {
                BE(c)->simd128->emit_vload_asm(c, BE(c)->fp_scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -(slot_off + 8)), out);
            }
            phys_src1 = BE(c)->fp_scratch_reg1;
        } else if (rc == REG_CLASS_XMM) {
            if (BE(c)->core.emit_load_fp_asm) {
                BE(c)->core.emit_load_fp_asm(c, BE(c)->fp_scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off), out);
            }
            phys_src1 = BE(c)->fp_scratch_reg1;
        } else {
            if (BE(c)->core.emit_load_asm)
                zc_adjacent_spill_load(c, previous, instr, rc, spill_src1, spill_src2, -slot_off, out);
            phys_src1 = BE(c)->scratch_reg1;
        }
    }
    if (spill_src2 >= 0 && !s228_sp && !s264_sp && !sh64_cnt_sp) {
        int32_t slot_off = spill_base_offset + (spill_src2 + 1) * 8;
        RegClass rc = regalloc_get_class_for_temp(&c->regalloc, instr->temp_src2);
        if (rc == REG_CLASS_VEC) {
            /* 16-byte home covers slots (S, S+1): see src1 reload. */
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vload_asm)) {
                BE(c)->simd128->emit_vload_asm(c, BE(c)->fp_scratch_reg2, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -(slot_off + 8)), out);
            }
            phys_src2 = BE(c)->fp_scratch_reg2;
        } else if (rc == REG_CLASS_XMM) {
            if (BE(c)->core.emit_load_fp_asm) {
                BE(c)->core.emit_load_fp_asm(c, BE(c)->fp_scratch_reg2, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off), out);
            }
            phys_src2 = BE(c)->fp_scratch_reg2;
        } else {
            if (BE(c)->core.emit_load_asm) {
                BE(c)->core.emit_load_asm(c, BE(c)->scratch_reg2, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off), out);
            }
            phys_src2 = BE(c)->scratch_reg2;
        }
    }
    if (spill_dst >= 0 && !d128_sp && !d64_sp) {
        RegClass rc = regalloc_get_class_for_temp(&c->regalloc, instr->temp_dest);
        if (instr->op == OP_RVV_VSSE || instr->op == OP_RVV_VSUXEI || instr->op == OP_V128_SCATTER) {
            int32_t slot_off = spill_base_offset + (spill_dst + 1) * 8;
            /* temp_dest is VEC class here: 16-byte home, see src1 reload. */
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vload_asm)) {
                BE(c)->simd128->emit_vload_asm(c, BE(c)->fp_scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -(slot_off + 8)), out);
            }
            phys_dst = BE(c)->fp_scratch_reg1;
        } else if (rc == REG_CLASS_VEC || rc == REG_CLASS_XMM) {
            phys_dst = BE(c)->fp_scratch_reg1;
        } else {
            phys_dst = BE(c)->scratch_reg1;
        }
    }

    /* Sprint 539: cmpxchg expected operand rides in imm64, outside
     * the src1/src2 spill reloads; reload a spilled expected into
     * the reserved register the atomic asm sequence preserves
     * (rax/x17/r8/t4, mirroring mc/atomic.c). */
    if (instr->op == OP_ATOMIC_CMPXCHG || instr->op == OP_ATOMIC_CMPXCHG_BOOL) {
        uint32_t exp_t = (uint32_t)instr->imm64;
        int spill_exp = (exp_t == TEMP_NONE) ? -1
            : regalloc_get_spill_slot_for_temp(&c->regalloc, (int)exp_t);
        if (spill_exp >= 0 && BE(c)->core.emit_load_asm) {
            int reg = BE(c)->isa == ISA_X86_64 ? 0 :
                      BE(c)->isa == ISA_AARCH64 ? 17 :
                      BE(c)->isa == ISA_AARCH32 ? 8 : 29;
            int32_t slot_off = spill_base_offset + (spill_exp + 1) * 8;
            BE(c)->core.emit_load_asm(c, reg, zero_cc_frame_base_reg(c),
                                      zero_cc_frame_disp(c, -slot_off), out);
        }
    }

    asm_emit_instruction_core(c, instr, idx, func_idx, phys_dst, phys_src1, phys_src2,
                              g128_dhi, g128_s1hi, g128_s2hi,
                              g64_dhi, g64_s1hi, g64_s2hi, out);

    /* C99 width semantics (Sprint 119, slice 2): canonicalize a
     * narrow-int result to its C width before any spill-back so the
     * stored value is the extended one. Mark-first: a C99 width mark
     * is a per-op parameter (byte widths 1/2/4 signed or 8+1/2/4
     * unsigned, plus bitfield bit widths 3..7) and a marked op is
     * never OVF-adjacent - the zero_san trap consumes the mark slot
     * (see below). OP_OVF_TRAP is never extended itself: its width is
     * CHECK metadata, not a value mark.
     *
     * Clean-value deferral: when the preceding ALU op's mark was
     * stolen by this OP_OVF_TRAP, the check must see the raw 64-bit
     * result and the flags the ALU op set. The trap frame therefore
     * emits the ALU result's tag-driven C99 extend AFTER the check
     * (same temp => same physical register). On values that survive
     * the check that deferred extend is a provable no-op: the check
     * traps exactly when the extension would change the value. An
     * in-place SEXTn/ZEXTn on the same temp after the trap makes the
     * deferred extend redundant too. */
    {
        const Instr *ext = NULL;
        int ew = 0, esign = 0;
        const Instr *buf = ir_get_buffer(c);
        size_t n = ir_get_count(c);
        if (instr->op == OP_OVF_TRAP && idx > 0) {
            const Instr *pv = &buf[idx - 1];
            if (pv->op != OP_OVF_TRAP && pv->temp_dest != TEMP_NONE &&
                pv->temp_dest == instr->temp_dest &&
                zc_tag_extend(c, pv, &ew, &esign) &&
                !zc_next_canonicalizes(c, idx + 1 < n ? &buf[idx + 1] : NULL,
                                       instr->temp_dest)) {
                ext = pv;
            }
        } else if (instr->op != OP_OVF_TRAP && instr->temp_dest != TEMP_NONE &&
                   zc_mark_extend(instr, &ew, &esign)) {
            ext = instr;
        }
        if (ext && BE(c)->core.emit_extend_asm) {
            BE(c)->core.emit_extend_asm(c, phys_dst, phys_dst, ew, esign, out);
        }
    }

    /* Persist the result (both halves for a wide spill). OP_OVF_TRAP has
     * no new result; its predecessor already persisted the value. */
    if (spill_dst >= 0 && instr->op != OP_OVF_TRAP && instr->op != OP_RVV_VSSE && instr->op != OP_RVV_VSUXEI && instr->op != OP_V128_SCATTER) {
        int32_t slot_off = spill_base_offset + (spill_dst + 1) * 8;
        if (d128_sp) {
            if (BE(c)->core.emit_store_asm) {
                BE(c)->core.emit_store_asm(c, g128_dlo, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off), out);
                BE(c)->core.emit_store_asm(c, g128_dhi, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off - 8), out);
            }
        } else if (d64_sp) {
            /* Sprint 170 (rv32 i64): ONE 8-byte slot - lo at slot*8, hi at
             * slot*8+4. */
            if (BE(c)->core.emit_store_asm) {
                BE(c)->core.emit_store_asm(c, g64_dlo, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off), out);
                BE(c)->core.emit_store_asm(c, g64_dhi, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off + 4), out);
            }
        } else if (regalloc_get_class_for_temp(&c->regalloc, instr->temp_dest) == REG_CLASS_VEC) {
            /* 16-byte home covers slots (S, S+1): see src1 reload. */
            if ((BE(c)->simd128 && BE(c)->simd128->emit_vstore_asm)) {
                BE(c)->simd128->emit_vstore_asm(c, BE(c)->fp_scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -(slot_off + 8)), out);
            }
        } else if (regalloc_get_class_for_temp(&c->regalloc, instr->temp_dest) == REG_CLASS_XMM) {
            if (BE(c)->core.emit_store_fp_asm) {
                BE(c)->core.emit_store_fp_asm(c, BE(c)->fp_scratch_reg1, zero_cc_frame_base_reg(c), zero_cc_frame_disp(c, -slot_off), out);
            }
        } else if (BE(c)->core.emit_store_asm) {
            *written = zc_adjacent_spill_store(c, instr, spill_dst, -slot_off, out);
        }
    }
}

void asm_emit_instruction(ZeroCCCompiler *c, const Instr *instr, size_t idx, size_t func_idx) {
    ZcAdjacentSpill written = {0};
    asm_emit_instruction_with_spill(c, instr, idx, func_idx, &written);
}

/* Emit all IR instructions as assembly */
void emit_ir_to_asm(ZeroCCCompiler *c, int32_t spill_base_offset) {
    c->regalloc.spill_base_offset = spill_base_offset;
    c->asm_st.cur_call_meta = NULL;
    const Instr *instrs = ir_get_buffer(c);
    size_t count = ir_get_count(c);
    c->lowering.fn_dirty_upper = ir_buffer_dirties_upper(instrs, count);
    size_t func_idx = c->lowering.current_func_idx;
    FILE *out = c->asm_st.out ? c->asm_st.out : stdout;
    ZcAdjacentSpill written = {0};
    for (size_t i = 0; i < count; i++) {
        if (i + 1 < count && zc_a64_struct_ldp(c, &instrs[i], &instrs[i + 1], out)) {
            written.valid = false; ++i; continue;
        }
        if (c->dwarf.enabled && instrs[i].line > 0) {
            fprintf(out, "\t.loc 1 %u %u\n", (unsigned)instrs[i].line, (unsigned)instrs[i].col);
        }
        asm_emit_instruction_with_spill(c, &instrs[i], i, func_idx, &written);
    }

    if (c->opts.sanitize_address && c->loc.stack_frame > 0) {
        FILE *out = c->asm_st.out ? c->asm_st.out : stdout;
        size_t fsize = (size_t)c->loc.stack_frame;
        size_t shadow_bytes = (fsize + 7) / 8;
        uint32_t unp_id = c->asm_st.san_check_seq++;
        if (c->tgt.isa == ISA_X86_64) {
            fprintf(out, "\t# AddressSanitizer unpoison stack frame\n");
            fprintf(out, "\tmovq\t%%rbp, %%r11\n");
            fprintf(out, "\tsubq\t$%zu, %%r11\n", fsize);
            fprintf(out, "\tshrq\t$3, %%r11\n");
            fprintf(out, "\tmovq\t__asan_shadow_offset(%%rip), %%r10\n");
            fprintf(out, "\taddq\t%%r10, %%r11\n");
            fprintf(out, "\tmovq\t$%zu, %%r10\n", shadow_bytes);
            fprintf(out, ".Lasan_unp_%u:\n", unp_id);
            fprintf(out, "\tmovb\t$0, (%%r11)\n");
            fprintf(out, "\tincq\t%%r11\n");
            fprintf(out, "\tdecq\t%%r10\n");
            fprintf(out, "\tjnz\t.Lasan_unp_%u\n", unp_id);
        } else if (c->tgt.isa == ISA_AARCH64) {
            fprintf(out, "\t// AddressSanitizer unpoison stack frame\n");
            fprintf(out, "\tsub\tx16, x29, #%zu\n", fsize);
            fprintf(out, "\tlsr\tx16, x16, #3\n");
            fprintf(out, "\tadrp\tx17, __asan_shadow_offset\n");
            fprintf(out, "\tldr\tx17, [x17, :lo12:__asan_shadow_offset]\n");
            fprintf(out, "\tadd\tx16, x16, x17\n");
            fprintf(out, "\tmov\tx17, #%zu\n", shadow_bytes);
            fprintf(out, ".Lasan_unp_%u:\n", unp_id);
            fprintf(out, "\tstrb\twzr, [x16], #1\n");
            fprintf(out, "\tsubs\tx17, x17, #1\n");
            fprintf(out, "\tb.ne\t.Lasan_unp_%u\n", unp_id);
        } else if (c->tgt.isa == ISA_RISCV64) {
            fprintf(out, "\t# AddressSanitizer unpoison stack frame\n");
            fprintf(out, "\taddi\tt3, s0, -%zu\n", fsize);
            fprintf(out, "\tsrli\tt3, t3, 3\n");
            fprintf(out, "\tla\tt4, __asan_shadow_offset\n");
            fprintf(out, "\tld\tt4, 0(t4)\n");
            fprintf(out, "\tadd\tt3, t3, t4\n");
            fprintf(out, "\tli\tt4, %zu\n", shadow_bytes);
            fprintf(out, ".Lasan_unp_%u:\n", unp_id);
            fprintf(out, "\tsb\tzero, 0(t3)\n");
            fprintf(out, "\taddi\tt3, t3, 1\n");
            fprintf(out, "\taddi\tt4, t4, -1\n");
            fprintf(out, "\tbnez\tt4, .Lasan_unp_%u\n", unp_id);
        }
    }
    if (c->lowering.has_stack_protector && BE(c)->core.emit_stack_guard_check_asm) {
        FILE *out = c->asm_st.out ? c->asm_st.out : stdout;
        BE(c)->core.emit_stack_guard_check_asm(c, c->lowering.canary_stack_off, out);
    }
    if (BE(c)->core.emit_epilogue_asm) {
        BE(c)->core.emit_epilogue_asm(c);
    }
}
