/* RISC-V text (GAS) emitters for inline asm, overflow traps and ASan checks, split out of riscv_asm.c */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/types/symbols.h"
#include "zero_cc/ir/asm_named_slot.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/regalloc.h"
#include "zero_cc/isa/riscv/riscv_internal.h"
void riscv_emit_inline_asm_asm(ZeroCCCompiler *c, size_t idx, FILE *out) {
    const Instr *instr = ir_get(c, idx);
    if (!instr) return;
    IRAsmArgs aa_view;
    const IRAsmArgs *aa = ir_asm_args_collect(c, idx, &aa_view);
    if (!aa || !aa->template_str) return;

    int first_out = -1;
    for (int o = 0; o < aa->op_count; o++) {
        if (aa->ops[o].kind == ZC_ASM_OP_OUT_R || aa->ops[o].kind == ZC_ASM_OP_INOUT_R ||
            aa->ops[o].kind == ZC_ASM_OP_OUT_M) {
            first_out = o;
            break;
        }
    }
    for (int o = 0; o < aa->op_count; o++) {
        const IRAsmOperand *op = &aa->ops[o];
        if (op->digit < 0 || first_out < 0) continue;
        int out_pos = first_out + op->digit;
        if (out_pos < 0 || out_pos >= aa->op_count) continue;
        const IRAsmOperand *oop = &aa->ops[out_pos];
        int out_phys = regalloc_get_reg_for_temp(&c->regalloc, oop->temp);
        int in_phys = regalloc_get_reg_for_temp(&c->regalloc, op->temp);
        const char *in_n = riscv_get_hw_reg_name(in_phys);
        const char *out_n = riscv_get_hw_reg_name(out_phys);
        if (strcmp(in_n, out_n) != 0) {
            fprintf(out, "\tmv\t%s, %s\n", out_n, in_n);
        }
    }

    fprintf(out, "#APP\n\t/* GNU asm */\n\t");
    const char *p = aa->template_str;
    while (*p) {
        if (*p == '%' && p[1]) {
            p++;
            if (*p == '%') {
                fputc('%', out);
                p++;
                continue;
            }
            if (*p == 'l') {
                if (p[1] == '[') {
                    p += 2;
                    char lname[64];
                    int llen = 0;
                    while (*p && *p != ']' && llen < 63) lname[llen++] = *p++;
                    lname[llen] = '\0';
                    if (*p == ']') p++;
                    int target_lbl = -1;
                    for (int li = 0; li < aa->goto_label_count; li++) {
                        if (strcmp(aa->goto_label_names[li], lname) == 0) {
                            target_lbl = (int)aa->goto_labels[li];
                            break;
                        }
                    }
                    if (target_lbl >= 0) {
                        fprintf(out, ".L%zu_%u", (size_t)c->lowering.current_func_idx, (unsigned)target_lbl);
                    } else {
                        fprintf(out, "%%bad_label");
                    }
                    continue;
                } else if (p[1] >= '0' && p[1] <= '9') {
                    int n = p[1] - '0';
                    p += 2;
                    int target_lbl = -1;
                    if (n >= aa->op_count && (n - aa->op_count) < aa->goto_label_count) {
                        target_lbl = (int)aa->goto_labels[n - aa->op_count];
                    } else if (n < aa->goto_label_count) {
                        target_lbl = (int)aa->goto_labels[n];
                    }
                    if (target_lbl >= 0) {
                        fprintf(out, ".L%zu_%u", (size_t)c->lowering.current_func_idx, (unsigned)target_lbl);
                    } else {
                        fprintf(out, "%%bad_label");
                    }
                    continue;
                }
            }

            int width = 0;
            int op_idx = zc_asm_decode_named_slot(&p, &width);
            if (op_idx < 0 && *p >= '0' && *p <= '9') op_idx = *p++ - '0';

            if (op_idx >= 0 && op_idx < aa->op_count) {
                const IRAsmOperand *op = &aa->ops[op_idx];
                int target_op = (op->digit >= 0 && first_out >= 0) ? (first_out + op->digit) : op_idx;
                const IRAsmOperand *top = &aa->ops[target_op];
                if (top->kind == ZC_ASM_OP_OUT_M || top->kind == ZC_ASM_OP_IN_M) {
                    int phys = regalloc_get_reg_for_temp(&c->regalloc, top->temp);
                    fprintf(out, "0(%s)", riscv_get_hw_reg_name(phys));
                } else {
                    int phys = regalloc_get_reg_for_temp(&c->regalloc, top->temp);
                    fprintf(out, "%s", riscv_get_hw_reg_name(phys));
                }
            } else {
                fputc('%', out);
            }
            continue;
        }
        if (*p == '\n') {
            fprintf(out, "\n\t");
            p++;
            continue;
        }
        fputc(*p, out);
        p++;
    }
    fprintf(out, "\n#NO_APP\n");
}

/* zero_san (Sprint 163+): compare-based signed-overflow check + unimp (text).
 * Mirrors riscv64_emit_ovf_trap (raw); ISA-aware (RV32/RV64). Uses a self-
 * contained label. Sprint 168: check temporaries live in t3/t4 (never
 * allocated to temps by LRA), never in `a`/`b` - the original in-place
 * clobber of the (assumed-dead) operands miscompiled -O2/-O3 when LICM kept
 * an operand live across the check (f64loop: hoisted addend destroyed by
 * `xor b, b, res`). */
void riscvasm_emit_san_report_block(ZeroCCCompiler *c, int res,
                                           int width, int op, FILE *out) {
    /* The value move comes first: `res` may be a0/a1, which the li's write. */
    fprintf(out, "\tmv\ta2, %s\n", BE(c)->core.get_hw_reg_name(res));
    fprintf(out, "\tli\ta0, %d\n", op);
    fprintf(out, "\tli\ta1, %d\n", width);
    fprintf(out, "\tcall\t__zerocsan_report\n");
}

void riscv64_emit_ovf_trap_asm(ZeroCCCompiler *c, int res, int a, int b,
                                      int width, int op, FILE *out) {
    bool is64 = (c->tgt.isa == ISA_RISCV64);
    const char *rn = BE(c)->core.get_hw_reg_name(res);
    const char *an = BE(c)->core.get_hw_reg_name(a);
    const char *bn = BE(c)->core.get_hw_reg_name(b);
    uint16_t lbl = c->ir.ovf_label++;
    char L[32];
    snprintf(L, sizeof L, ".Lovf_%u", (unsigned)lbl);
    /* Follow-on (Sprint 166): div-by-zero / shift-count checks (mirrors the
     * raw emitter; must precede the RV64 width<8 round-trip early-return).
     * The divisor/count temp is in temp_dest (`res`; src1 is TEMP_NONE for
     * these ops); the check precedes the div/shift. Both are skip-when-ok. */
    if (op == ZC_OVF_OP_DIV_ZERO || op == ZC_OVF_OP_REM_ZERO ||
        op == ZC_OVF_OP_NULL_PTR || op == ZC_OVF_OP_PTR_OVERFLOW) {
        /* bne res, zero, L; unimp  (trap if divisor/ptr == 0) */
        fprintf(out, "\tbne\t%s, zero, %s\n", rn, L);
        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, L, out);
        return;
    }
    if (op == ZC_OVF_OP_VLA_BOUND) {
        fprintf(out, "\tbgt\t%s, zero, %s\n", rn, L);
        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, L, out);
        return;
    }
    if (op == ZC_OVF_OP_BOOL_ENUM) {
        fprintf(out, "\tli\t%s, 1\n", BE(c)->core.get_hw_reg_name(29));
        fprintf(out, "\tbleu\t%s, %s, %s\n", rn, BE(c)->core.get_hw_reg_name(29), L);
        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, L, out);
        return;
    }
    if (op == ZC_OVF_OP_SHIFT_COUNT) {
        /* li t4, W; bge res, zero, L; unimp; L: blt res, t4, L2; unimp; L2:
         * (W = width*8 bits; t4 is the check scratch - never t0, which may
         * hold the spill-reloaded count). */
        char L2[32];
        uint16_t lbl2 = c->ir.ovf_label++;
        snprintf(L2, sizeof L2, ".Lovf_%u", (unsigned)lbl2);
        fprintf(out, "\tli\t%s, %d\n", BE(c)->core.get_hw_reg_name(29), width * 8);
        fprintf(out, "\tbge\t%s, zero, %s\n", rn, L);   /* res >= 0: no trap */
        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);                   /* unimp: res < 0 */
        BE(c)->core.emit_label_asm(c, L, out);               /* L: */
        fprintf(out, "\tblt\t%s, %s, %s\n", rn, BE(c)->core.get_hw_reg_name(29), L2); /* res < W: no trap */
        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);                   /* unimp: res >= W */
        BE(c)->core.emit_label_asm(c, L2, out);              /* L2: */
        return;
    }
    if (width < 8 && is64) {
        /* RV64: sign-extension round-trip; t3 is the scratch. */
        fprintf(out, "\tslli\t%s, %s, 32\n", BE(c)->core.get_hw_reg_name(28), rn);   /* t3 = res << 32 */
        fprintf(out, "\tsrai\t%s, %s, 32\n", BE(c)->core.get_hw_reg_name(28), BE(c)->core.get_hw_reg_name(28)); /* t3 = t3 >> 32 (arith) */
        fprintf(out, "\tbeq\t%s, %s, %s\n", rn, BE(c)->core.get_hw_reg_name(28), L); /* skip unimp if fits */
        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);                   /* unimp */
        BE(c)->core.emit_label_asm(c, L, out);               /* L: */
        return;
    }
    int asr_sh = is64 ? 63 : 31;
    if (op == ZC_OVF_OP_MUL) {
        /* t3 = high(a*b); t4 = signext(res); operands left intact. */
        fprintf(out, "\tmulh\t%s, %s, %s\n", BE(c)->core.get_hw_reg_name(28), an, bn);
        fprintf(out, "\tsrai\t%s, %s, %d\n", BE(c)->core.get_hw_reg_name(29), rn, asr_sh);
        fprintf(out, "\tbeq\t%s, %s, %s\n", BE(c)->core.get_hw_reg_name(28), BE(c)->core.get_hw_reg_name(29), L);   /* skip unimp if equal */
        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, res, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);                   /* unimp */
        BE(c)->core.emit_label_asm(c, L, out);               /* L: */
        return;
    }
    if (op == ZC_OVF_OP_SUB) {
        /* ovf = signbit((a^res) & (a^b)); t3/t4 are the temporaries. */
        BE(c)->core.emit_xor_asm(c, 28, res, a, out);        /* xor t3, res, a */
        BE(c)->core.emit_xor_asm(c, 29, a, b, out);          /* xor t4, a, b */
    } else { /* ADD: ovf = signbit((a^res) & (b^res)) */
        BE(c)->core.emit_xor_asm(c, 28, a, res, out);        /* xor t3, a, res */
        BE(c)->core.emit_xor_asm(c, 29, b, res, out);        /* xor t4, b, res */
    }
    BE(c)->core.emit_and_asm(c, 28, 28, 29, out);            /* and t3, t3, t4 */
    fprintf(out, "\tbge\t%s, zero, %s\n", BE(c)->core.get_hw_reg_name(28), L); /* skip unimp if t3 >= 0 */
    if (c->opts.sanitize_report)
        riscvasm_emit_san_report_block(c, res, width, op, out);
    BE(c)->core.emit_trap_asm(c, out);                       /* unimp */
    BE(c)->core.emit_label_asm(c, L, out);                   /* L: */
}

void riscv64_emit_asan_check_asm(ZeroCCCompiler *c, int phys, int size, int is_write, FILE *out) {
    const char *reg = BE(c)->core.get_hw_reg_name(phys);
    uint32_t check_id = c->asm_st.san_check_seq++;
    fprintf(out, "\t# AddressSanitizer memory access check\n");
    fprintf(out, "\tsrli\tt3, %s, 3\n", reg);
    fprintf(out, "\tla\tt4, __asan_shadow_offset\n");
    fprintf(out, "\tld\tt4, 0(t4)\n");
    fprintf(out, "\tadd\tt3, t4, t3\n");
    fprintf(out, "\tlbu\tt4, 0(t3)\n");
    fprintf(out, "\tbeqz\tt4, .Lasan_ok_%u\n", check_id);
    fprintf(out, "\tli\tt3, 7\n");
    fprintf(out, "\tbgtu\tt4, t3, .Lasan_fail_%u\n", check_id);
    fprintf(out, "\tandi\tt3, %s, 7\n", reg);
    fprintf(out, "\taddi\tt3, t3, %d\n", size);
    fprintf(out, "\tbleu\tt3, t4, .Lasan_ok_%u\n", check_id);
    fprintf(out, ".Lasan_fail_%u:\n", check_id);
    fprintf(out, "\tmv\ta0, %s\n", reg);
    fprintf(out, "\tli\ta1, %d\n", size);
    fprintf(out, "\tli\ta2, %d\n", is_write);
    fprintf(out, "\tmv\ta3, t4\n");
    fprintf(out, "\tcall\t__asan_report_error\n");
    fprintf(out, ".Lasan_ok_%u:\n", check_id);
}

void riscv32_emit_ovf_trap64_asm(ZeroCCCompiler *c, int rlo, int rhi,
                                        int alo, int ahi, int blo, int bhi,
                                        int width, int op, FILE *out) {
    if (op == ZC_OVF_OP_MUL && c->tgt.no_muldiv) {
        /* The check branches over its multiplies by fixed offsets. */
        diag_report_error_at_token(c, "64-bit overflow-checked multiply is not supported without M yet");
        return;
    }
    uint16_t lbl = c->ir.ovf_label++;
    char Lskip[32];
    snprintf(Lskip, sizeof Lskip, ".Lovf_%u", (unsigned)lbl);

    if (op == ZC_OVF_OP_DIV_ZERO || op == ZC_OVF_OP_REM_ZERO ||
        op == ZC_OVF_OP_NULL_PTR || op == ZC_OVF_OP_PTR_OVERFLOW) {
        const char *rn_lo = BE(c)->core.get_hw_reg_name(rlo);
        const char *rn_hi = BE(c)->core.get_hw_reg_name(rhi);
        fprintf(out, "\tor\tt0, %s, %s\n", rn_lo, rn_hi);
        fprintf(out, "\tbne\tt0, zero, %s\n", Lskip);
        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, rlo, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, Lskip, out);
        return;
    }
    if (op == ZC_OVF_OP_VLA_BOUND) {
        const char *rn_lo = BE(c)->core.get_hw_reg_name(rlo);
        fprintf(out, "\tbgt\t%s, zero, %s\n", rn_lo, Lskip);
        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, rlo, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, Lskip, out);
        return;
    }
    if (op == ZC_OVF_OP_BOOL_ENUM) {
        const char *rn_lo = BE(c)->core.get_hw_reg_name(rlo);
        fprintf(out, "\tli\tt5, 1\n");
        fprintf(out, "\tbleu\t%s, t5, %s\n", rn_lo, Lskip);
        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, rlo, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, Lskip, out);
        return;
    }
    if (op == ZC_OVF_OP_SHIFT_COUNT) {
        const char *rn_lo = BE(c)->core.get_hw_reg_name(rlo);
        uint16_t lbl2 = c->ir.ovf_label++;
        char L2[32];
        snprintf(L2, sizeof L2, ".Lovf_%u", (unsigned)lbl2);
        fprintf(out, "\tli\tt5, %d\n", width * 8);
        fprintf(out, "\tbge\t%s, zero, %s\n", rn_lo, Lskip);
        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, rlo, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, Lskip, out);
        fprintf(out, "\tblt\t%s, t5, %s\n", rn_lo, L2);
        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, rlo, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, L2, out);
        return;
    }
    if (op == ZC_OVF_OP_ADD) {
        const char *an_hi = BE(c)->core.get_hw_reg_name(ahi);
        const char *bn_hi = BE(c)->core.get_hw_reg_name(bhi);
        const char *rn_hi = BE(c)->core.get_hw_reg_name(rhi);
        fprintf(out, "\txor\tt0, %s, %s\n", an_hi, rn_hi);
        fprintf(out, "\txor\tt2, %s, %s\n", bn_hi, rn_hi);
        fprintf(out, "\tand\tt0, t0, t2\n");
        fprintf(out, "\tbge\tt0, zero, %s\n", Lskip);
        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, rlo, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, Lskip, out);
        return;
    }
    if (op == ZC_OVF_OP_SUB) {
        const char *an_hi = BE(c)->core.get_hw_reg_name(ahi);
        const char *bn_hi = BE(c)->core.get_hw_reg_name(bhi);
        const char *rn_hi = BE(c)->core.get_hw_reg_name(rhi);
        fprintf(out, "\txor\tt0, %s, %s\n", rn_hi, an_hi);
        fprintf(out, "\txor\tt2, %s, %s\n", an_hi, bn_hi);
        fprintf(out, "\tand\tt0, t0, t2\n");
        fprintf(out, "\tbge\tt0, zero, %s\n", Lskip);
        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, rlo, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, Lskip, out);
        return;
    }
    if (op == ZC_OVF_OP_MUL) {
        const char *an_lo = BE(c)->core.get_hw_reg_name(alo);
        const char *an_hi = BE(c)->core.get_hw_reg_name(ahi);
        const char *bn_lo = BE(c)->core.get_hw_reg_name(blo);
        const char *bn_hi = BE(c)->core.get_hw_reg_name(bhi);
        const char *rn_hi = BE(c)->core.get_hw_reg_name(rhi);
        uint16_t lbl_slow = c->ir.ovf_label++;
        char Lslow[32];
        snprintf(Lslow, sizeof Lslow, ".Lovf_%u", (unsigned)lbl_slow);

        fprintf(out, "\tsrai\tt0, %s, 31\n", an_lo);
        fprintf(out, "\tbne\t%s, t0, %s\n", an_hi, Lslow);
        fprintf(out, "\tsrai\tt0, %s, 31\n", bn_lo);
        fprintf(out, "\tbeq\t%s, t0, %s\n", bn_hi, Lskip);

        BE(c)->core.emit_label_asm(c, Lslow, out);
        fprintf(out, "\tmulhu\tt0, %s, %s\n", an_lo, bn_lo);
        fprintf(out, "\tmul\tt2, %s, %s\n", an_hi, bn_lo);
        fprintf(out, "\tadd\tt0, t0, t2\n");
        fprintf(out, "\tsltu\tt5, t0, t2\n");
        fprintf(out, "\tmul\tt2, %s, %s\n", an_lo, bn_hi);
        fprintf(out, "\tadd\tt0, t0, t2\n");
        fprintf(out, "\tsltu\tt2, t0, t2\n");
        fprintf(out, "\tadd\tt5, t5, t2\n");
        fprintf(out, "\tmulhsu\tt0, %s, %s\n", an_hi, bn_lo);
        fprintf(out, "\tmulhsu\tt2, %s, %s\n", bn_hi, an_lo);
        fprintf(out, "\tadd\tt0, t0, t2\n");
        fprintf(out, "\tmul\tt2, %s, %s\n", an_hi, bn_hi);
        fprintf(out, "\tadd\tt0, t0, t2\n");
        fprintf(out, "\tadd\tt0, t0, t5\n");
        fprintf(out, "\tsrai\tt2, %s, 31\n", rn_hi);
        fprintf(out, "\tbeq\tt0, t2, %s\n", Lskip);

        if (c->opts.sanitize_report)
            riscvasm_emit_san_report_block(c, rlo, width, op, out);
        BE(c)->core.emit_trap_asm(c, out);
        BE(c)->core.emit_label_asm(c, Lskip, out);
        return;
    }
}

/* Text form of the VLA anchor in riscv64_emit_vla_alloc. */
void riscv_emit_vla_anchor_asm(ZeroCCCompiler *c, FILE *out) {
    static int seq;
    int32_t slot = c->lowering.vla.cur_sp_slot_disp;
    if (slot == 0) return;
    int base = zero_cc_frame_base_reg(c), n = ++seq;
    riscv_emit_load_asm(c, 31, base, zero_cc_frame_disp(c, slot), out);
    fprintf(out, "\tbnez\tt6, .Lvla_anc_%d\n\tmv\tt6, sp\n.Lvla_anc_%d:\n", n, n);
    riscv_emit_store_asm(c, 31, base, zero_cc_frame_disp(c, slot), out);
    fprintf(out, "\tmv\tsp, t6\n");
}
