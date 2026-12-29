/* AST Lowering - inline assembly statement (Sprint 974 split
 * from stmt.c for SIZ001) */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/asm_template.h"

static int zc_asm_fixed_letter_reg(const char ch) {
    switch (ch) {
        case 'a': return 0;  /* rax */
        case 'b': return 3;  /* rbx */
        case 'c': return 1;  /* rcx */
        case 'd': return 2;  /* rdx */
        case 'S': return 6;  /* rsi */
        case 'D': return 7;  /* rdi */
        default: return -1;
    }
}

/* Resolve a fixed-register constraint letter to an allocatable hardware
 * register (a/b/c/d/S/D). Returns 1 on success (pool set), 0 after
 * reporting a clean diagnostic. */
static int zc_asm_fixed_letter_ok(ZeroCCCompiler *c, char body, int *pool) {
    if (BE(c)->isa != ISA_X86_64) {
        diag_report_error_at_token(c, "fixed-register asm constraints (a/b/c/d/S/D) are x86-64 specific");
        return 0;
    }
    int p = zc_asm_fixed_letter_reg(body);
    if (p < 0) {
        diag_report_error_at_token(c, "asm constraint not supported (r/m/a/b/c/d/S/D)");
        return 0;
    }
    *pool = p;
    return 1;
}

/* Width (bits) of an r-constraint operand from its C type; -1 on a
 * Phase-1-unsupported operand type (FP, struct, 128-bit, unknown). */
static int zc_asm_r_operand_width(ZeroCCCompiler *c, ZeroCCASTNode *expr, int *ok) {
    *ok = 1;
    if (!expr) { *ok = 0; return -1; }
    TypeInfo *ti = ast_node_get_typeinfo(c, expr);
    if (!ti) { *ok = 0; return -1; }
    if (type_is_struct_or_union(ti)) { *ok = 0; return -1; }
    if (ti->kind == TYPE_KIND_FLOAT || ti->kind == TYPE_KIND_DOUBLE) { *ok = 0; return -1; }
    size_t sz = type_size(ti);
    if (sz == 1) return 8;
    if (sz == 2) return 16;
    if (sz == 4) return 32;
    if (sz == 8) return 64;
    *ok = 0;  /* 128-bit / incomplete / odd */
    return -1;
}

/* Phase 1: an asm operand that names a location (m input/output, or an
 * r/fixed output stored back after the asm) must be directly addressable -
 * the same lvalue forms `&` accepts (semantic/expr.c expr_is_lvalue),
 * minus the __real/__imag part extractors. A value operand like `a + b`
 * would otherwise be dereferenced as a pointer by the memory form. */
static bool zc_asm_expr_is_lvalue(const ZeroCCASTNode *node) {
    if (!node) return false;
    switch (node->tag) {
        case NODE_IDENT:
        case NODE_MEMBER:
        case NODE_INDEX:
        case NODE_COMPOUND_LIT:
            return true;
        case NODE_UNOP:
            return (node->aux.op == '*' || node->aux.op == TK_STAR);
        default:
            return false;
    }
}

/* Record an asm operand temp (no_spill) with optional fixed-register
 * pre-coloring for the current function. */
static void zc_asm_record_operand_temp(ZeroCCCompiler *c, int temp, int fixed_reg) {
    if (c->asm_st.operand_count >= c->asm_st.operand_cap) {
        size_t ncap = c->asm_st.operand_cap ? c->asm_st.operand_cap * 2 : 16;
        int *nt = realloc(c->asm_st.operand_temps, ncap * sizeof(int));
        if (!nt) return;
        int *nr = realloc(c->asm_st.fixed_regs, ncap * sizeof(int));
        if (!nr) { free(nt); return; }
        c->asm_st.operand_temps = nt;
        c->asm_st.fixed_regs = nr;
        c->asm_st.operand_cap = ncap;
    }
    c->asm_st.operand_temps[c->asm_st.operand_count] = temp;
    c->asm_st.fixed_regs[c->asm_st.operand_count] = fixed_reg;
    c->asm_st.operand_count++;
}

/* GNU inline asm (Sprint 135, Phase 1: x86-64 AOT text path).
 * Constraint subset: r/m with = / + prefixes, matching digits 0-7, and the
 * x86 fixed-register letters a/b/c/d/S/D. Clobbers: "memory", "cc" and
 * GPR names. Everything else is a clean reject with a clean diagnostic. */
void lower_asm_stmt(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
    if (node->int_val < 0 || (size_t)node->int_val >= c->asm_st.stmt_count) return;
    ZeroCCAsmStmt *as = &c->asm_st.stmts[node->int_val];

    if (!c->asm_st.emit && !BE(c)->core.emit_inline_asm_mc) {
        diag_report_error_at_token(c,
            "inline asm machine-code emission is not supported on this target");
        c->diag.had_error = 1;
        return;
    }
    if (BE(c)->isa != ISA_X86_64 && BE(c)->isa != ISA_AARCH64 &&
        BE(c)->isa != ISA_RISCV64 && BE(c)->isa != ISA_RISCV32) {
        diag_report_error_at_token(c,
            "inline asm is not supported on this target architecture");
        c->diag.had_error = 1;
        return;
    }
    if (!as->template_str) return;

    IRAsmArgs aa;
    memset(&aa, 0, sizeof(aa));
    aa.template_str = as->template_str;
    aa.op_count = 0;
    aa.has_memory = as->is_volatile;  /* volatile asm: full memory barrier */
    aa.is_goto = as->is_goto;
    aa.goto_label_count = as->goto_label_count;
    for (int i = 0; i < as->goto_label_count; i++) {
        /* Sprint 154: the name is emitted into the stream as a pointer to
         * the parser asm-stmt's own char[64] (stable for the whole
         * compilation) - no copy needed anymore. */
        /* `%l[name]` spells the source name, without the `__label__` suffix. */
        const char *dot = strchr(as->goto_labels[i], '.');
        aa.goto_label_names[i] = as->goto_labels[i];
        if (dot) {
            char base[sizeof(as->goto_labels[i])];
            snprintf(base, sizeof(base), "%.*s", (int)(dot - as->goto_labels[i]), as->goto_labels[i]);
            aa.goto_label_names[i] = zero_cc_intern_string(c, base);
        }
        aa.goto_labels[i] = get_or_create_user_ir_label(c, as->goto_labels[i]);
    }
    if (as->is_goto) aa.has_memory = 1;

    /* --- Clobbers --- */
    for (int i = 0; i < as->clobber_count; i++) {
        const char *cb = as->clobber_names[i];
        if (strcmp(cb, "memory") == 0) { aa.has_memory = 1; continue; }
        if (strcmp(cb, "cc") == 0) continue;  /* IR keeps no implicit flags */
        int pool = -1;
        for (int r = 0; r < BE(c)->regs->num_int_regs; r++) {
            const char *hw_n = BE(c)->core.get_hw_reg_name(r);
            if (hw_n && strcmp(cb, hw_n) == 0) { pool = r; break; }
            if (BE(c)->isa == ISA_AARCH64 && cb[0] == 'w' && hw_n && hw_n[0] == 'x' && strcmp(cb + 1, hw_n + 1) == 0) {
                pool = r; break;
            }
            if ((BE(c)->isa == ISA_RISCV64 || BE(c)->isa == ISA_RISCV32) && cb[0] == 'x' && atoi(cb + 1) == r) {
                pool = r; break;
            }
            if (BE(c)->isa == ISA_X86_64 && hw_n) {
                if (cb[0] == 'e' && hw_n[0] == 'r' && strcmp(cb + 1, hw_n + 1) == 0) { pool = r; break; }
                if (cb[0] == 'r' && hw_n[0] == 'r') {
                    size_t hlen = strlen(hw_n);
                    if (strncmp(cb, hw_n, hlen) == 0 && (cb[hlen] == 'd' || cb[hlen] == 'w' || cb[hlen] == 'b') && cb[hlen + 1] == '\0') { pool = r; break; }
                }
            }
        }
        if (pool < 0) {
            diag_report_error_at_token(c,
                "inline asm clobber register not recognized for target architecture");
            c->diag.had_error = 1;
            return;
        }
        if (pool == BE(c)->sp_reg || pool == BE(c)->fp_reg) {
            diag_report_error_at_token(c, "inline asm cannot clobber stack pointer or frame pointer");
            c->diag.had_error = 1;
            return;
        }
        aa.clobber_mask |= (1u << pool);
    }

    /* --- Parse constraints (outputs first, then inputs) --- */
    int out_kind[ZC_ASM_MAX_OPS];   /* ZC_ASM_OP_* for r/m */
    int out_width[ZC_ASM_MAX_OPS];  /* bits for r ops */
    int out_fixed[ZC_ASM_MAX_OPS];  /* pool index or -1 */
    int in_kind[ZC_ASM_MAX_OPS];
    int in_width[ZC_ASM_MAX_OPS];
    int in_fixed[ZC_ASM_MAX_OPS];
    int in_digit[ZC_ASM_MAX_OPS];   /* 0..7 or -1 */
    for (int i = 0; i < as->out_count; i++) out_fixed[i] = -1;
    for (int i = 0; i < as->in_count; i++) { in_fixed[i] = -1; in_digit[i] = -1; }

    for (int i = 0; i < as->out_count; i++) {
        const char *cs = as->out_constraints[i];
        size_t off = 0;
        if (cs[0] == '=') off = 1;
        else if (cs[0] == '+') off = 1;
        else {
            diag_report_error_at_token(c, "asm output operand requires '=' or '+' prefix");
            c->diag.had_error = 1;
            return;
        }
        if (cs[off] == '&') off++;
        char body = cs[off];
        if (cs[off + 1] != '\0' && body != 'r' && body != 'm') {
            diag_report_error_at_token(c, "asm constraint not supported in Phase 1 (r/m/a/b/c/d/S/D)");
            c->diag.had_error = 1;
            return;
        }
        int ok = 1;
        if (body == 'r') {
            if (!zc_asm_expr_is_lvalue(zero_cc_ast_get(arena, as->out_exprs[i]))) {
                diag_report_error_at_token(c, "asm r output operand must be an lvalue");
                c->diag.had_error = 1;
                return;
            }
            int w = zc_asm_r_operand_width(c, zero_cc_ast_get(arena, as->out_exprs[i]), &ok);
            if (!ok) {
                diag_report_error_at_token(c, "asm r operand must be an integer or pointer scalar");
                c->diag.had_error = 1;
                return;
            }
            out_width[i] = w;
            out_kind[i] = (cs[0] == '+') ? ZC_ASM_OP_INOUT_R : ZC_ASM_OP_OUT_R;
        } else if (body == 'm') {
            if (!zc_asm_expr_is_lvalue(zero_cc_ast_get(arena, as->out_exprs[i]))) {
                diag_report_error_at_token(c, "asm m operand must be directly addressable (an lvalue)");
                c->diag.had_error = 1;
                return;
            }
            out_width[i] = 0;
            out_kind[i] = ZC_ASM_OP_OUT_M;
        } else {
            int pool;
            if (!zc_asm_fixed_letter_ok(c, body, &pool)) {
                c->diag.had_error = 1;
                return;
            }
            if (!zc_asm_expr_is_lvalue(zero_cc_ast_get(arena, as->out_exprs[i]))) {
                diag_report_error_at_token(c, "asm r output operand must be an lvalue");
                c->diag.had_error = 1;
                return;
            }
            int w = zc_asm_r_operand_width(c, zero_cc_ast_get(arena, as->out_exprs[i]), &ok);
            if (!ok) {
                diag_report_error_at_token(c, "asm r operand must be an integer or pointer scalar");
                c->diag.had_error = 1;
                return;
            }
            out_width[i] = w;
            out_fixed[i] = pool;
            out_kind[i] = (cs[0] == '+') ? ZC_ASM_OP_INOUT_R : ZC_ASM_OP_OUT_R;
        }
    }

    for (int i = 0; i < as->in_count; i++) {
        const char *cs = as->in_constraints[i];
        char body = cs[0];
        if (body >= '0' && body <= '7') {
            in_digit[i] = body - '0';
            if (in_digit[i] >= as->out_count ||
                (out_kind[in_digit[i]] != ZC_ASM_OP_OUT_R &&
                 out_kind[in_digit[i]] != ZC_ASM_OP_INOUT_R)) {
                diag_report_error_at_token(c, "asm matching-digit input requires an r output");
                c->diag.had_error = 1;
                return;
            }
            in_kind[i] = ZC_ASM_OP_IN_R;
            in_width[i] = 0;  /* materialized into the output register */
            continue;
        }
        if (body == '&') {
            diag_report_error_at_token(c, "asm earlyclobber '&' operand not supported in Phase 1");
            c->diag.had_error = 1;
            return;
        }
        if (cs[1] != '\0' && body != 'r' && body != 'm' && body != 'i' && body != 'n') {
            diag_report_error_at_token(c, "asm constraint not supported in Phase 1 (r/m/a/b/c/d/S/D/0-7/i/n)");
            c->diag.had_error = 1;
            return;
        }
        int ok = 1;
        if (body == 'r' || body == 'i' || body == 'n') {
            int w = zc_asm_r_operand_width(c, zero_cc_ast_get(arena, as->in_exprs[i]), &ok);
            if (!ok) {
                diag_report_error_at_token(c, "asm r operand must be an integer or pointer scalar");
                c->diag.had_error = 1;
                return;
            }
            in_width[i] = w;
            in_kind[i] = ZC_ASM_OP_IN_R;
        } else if (body == 'm') {
            if (!zc_asm_expr_is_lvalue(zero_cc_ast_get(arena, as->in_exprs[i]))) {
                diag_report_error_at_token(c, "asm m operand must be directly addressable (an lvalue)");
                c->diag.had_error = 1;
                return;
            }
            in_width[i] = 0;
            in_kind[i] = ZC_ASM_OP_IN_M;
        } else {
            int pool;
            if (!zc_asm_fixed_letter_ok(c, body, &pool)) {
                c->diag.had_error = 1;
                return;
            }
            int w = zc_asm_r_operand_width(c, zero_cc_ast_get(arena, as->in_exprs[i]), &ok);
            if (!ok) {
                diag_report_error_at_token(c, "asm r operand must be an integer or pointer scalar");
                c->diag.had_error = 1;
                return;
            }
            in_width[i] = w;
            in_fixed[i] = pool;
            in_kind[i] = ZC_ASM_OP_IN_R;
        }
    }

    /* --- Materialize operand temps (all BEFORE the asm). Outputs first so
     * digit-matched inputs can seed their "=r" output register; input
     * values are pure loads/LEAs and their order is unobservable. --- */
    int in_temp[ZC_ASM_MAX_OPS];
    int out_temp[ZC_ASM_MAX_OPS];
    int out_addr[ZC_ASM_MAX_OPS];   /* lvalue address temp (r outputs / m outputs) */
    for (int i = 0; i < as->out_count; i++) {
        out_addr[i] = TEMP_NONE;
        if (out_kind[i] == ZC_ASM_OP_OUT_M) {
            /* Address operand, live at the asm */
            out_addr[i] = zero_cc_lower_lvalue_addr(c, arena, as->out_exprs[i]);
            c->expr.is_float = 0;
            zc_asm_record_operand_temp(c, out_addr[i], -1);
            out_temp[i] = out_addr[i];
        } else {
            /* r output: the lvalue address is materialized before the asm
             * (operand-address evaluation order) and the value stored after */
            out_addr[i] = zero_cc_lower_lvalue_addr(c, arena, as->out_exprs[i]);
            c->expr.is_float = 0;
            out_temp[i] = zc_alloc_temp(c);
            zc_asm_record_operand_temp(c, out_temp[i], out_fixed[i]);
            if (out_kind[i] == ZC_ASM_OP_INOUT_R) {
                /* '+r': the lvalue's current value is the operand's initial
                * value - load it into the output temp so the template sees
                * it in the operand register (OP_ASM then redefines it). */
                switch (out_width[i]) {
                    case 8:  ir_emit(c, (Instr){.op = OP_LOAD_BYTE, .temp_dest = out_temp[i], .temp_src1 = out_addr[i], .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0}); break;
                    case 16: ir_emit_load_16(c, (uint32_t)out_temp[i], (uint32_t)out_addr[i]); break;
                    case 32: ir_emit_load_32(c, (uint32_t)out_temp[i], (uint32_t)out_addr[i]); break;
                    default: ir_emit_deref(c, (uint32_t)out_temp[i], (uint32_t)out_addr[i]); break;
                }
            }
        }
    }

    for (int i = 0; i < as->in_count; i++) {
        if (in_digit[i] >= 0) {
            /* Digit-matched: shares the referenced output's register. For
             * "=r" the input expression seeds the register (GCC semantics);
             * for "+r" the register already holds the lvalue's value. */
            if (out_kind[in_digit[i]] == ZC_ASM_OP_OUT_R) {
                int t = lower_expr(c, arena, as->in_exprs[i]);
                c->expr.is_float = 0;
                ir_emit(c, (Instr){.op = OP_MOV_REG, .temp_dest = out_temp[in_digit[i]],
                                   .temp_src1 = t, .temp_src2= TEMP_NONE,
                                   .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                                   .imm = 0, .label_idx = 0});
            }
            in_temp[i] = out_temp[in_digit[i]];
            in_width[i] = out_width[in_digit[i]];
            continue;
        }
        if (in_kind[i] == ZC_ASM_OP_IN_R) {
            in_temp[i] = lower_expr(c, arena, as->in_exprs[i]);
            c->expr.is_float = 0;
        } else {
            in_temp[i] = zero_cc_lower_lvalue_addr(c, arena, as->in_exprs[i]);
            c->expr.is_float = 0;
        }
        zc_asm_record_operand_temp(c, in_temp[i], in_fixed[i]);
    }

    /* --- Record operands: outputs first (GCC %0..%n-1), then inputs --- */
    for (int i = 0; i < as->out_count; i++) {
        if (aa.op_count >= 16) {
            diag_report_error_at_token(c, "too many asm operands (max 16)");
            c->diag.had_error = 1;
            return;
        }
        IRAsmOperand *op = &aa.ops[aa.op_count++];
        memset(op, 0, sizeof(*op));
        op->kind = (uint8_t)out_kind[i];
        op->width = (uint8_t)out_width[i];
        op->digit = (out_kind[i] == ZC_ASM_OP_INOUT_R) ? (int16_t)i : -1;
        op->fixed_reg = (int16_t)out_fixed[i];
        op->temp = out_temp[i];
    }

    /* --- Record inputs after outputs: GCC template numbering is %0 = first
     * output, ..., then inputs. --- */
    for (int i = 0; i < as->in_count; i++) {
        if (aa.op_count >= 16) {
            diag_report_error_at_token(c, "too many asm operands (max 16)");
            c->diag.had_error = 1;
            return;
        }
        IRAsmOperand *op = &aa.ops[aa.op_count++];
        memset(op, 0, sizeof(*op));
        op->kind = (uint8_t)in_kind[i];
        op->width = (uint8_t)in_width[i];
        op->digit = (int16_t)in_digit[i];
        op->fixed_reg = (int16_t)in_fixed[i];
        op->temp = in_temp[i];
    }

    if (!lower_asm_validate_template(c, as, &aa)) return;

    /* --- The OP_ASM itself (Sprint 154: the payload travels in the
     * instruction stream with the anchor - no side table).  One
     * OP_ASM_ARG per operand (template order), then one OP_ASM_LABEL per
     * goto label; ir_asm_args_collect rebuilds the IRAsmArgs view for the
     * emitters. --- */
    ir_emit(c, (Instr){.op = OP_ASM,
                       .temp_dest = (uint32_t)aa.op_count,
                       .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE,
                       .cond = (uint8_t)(aa.has_memory | (aa.is_goto << 1)),
                       .flags_out = 0xFF, .flags_in = 0xFF,
                       .width = (uint8_t)aa.goto_label_count,
                       .imm = (int16_t)aa.clobber_mask,
                       .imm64 = (int64_t)(intptr_t)aa.template_str,
                       .label_idx = 0});
    for (int o = 0; o < aa.op_count; o++) {
        const IRAsmOperand *opn = &aa.ops[o];
        ir_emit(c, (Instr){.op = OP_ASM_ARG,
                           .temp_dest= TEMP_NONE,
                           .temp_src1 = (uint32_t)opn->temp,
                           .temp_src2= TEMP_NONE,
                           .cond = opn->kind,
                           .flags_out = 0xFF, .flags_in = 0xFF,
                           .width = opn->width,
                           .imm = opn->digit,
                           .label_idx = 0,
                           .imm64 = (int64_t)opn->fixed_reg});
    }
    for (int g = 0; g < aa.goto_label_count; g++) {
        ir_emit(c, (Instr){.op = OP_ASM_LABEL,
                           .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE,
                           .temp_src2= TEMP_NONE, .cond = 0,
                           .flags_out = 0xFF, .flags_in = 0xFF,
                           .width = 0, .imm = 0,
                           .imm64 = (int64_t)(intptr_t)aa.goto_label_names[g],
                           .label_idx = aa.goto_labels[g]});
    }

    /* --- Post-asm: store r outputs back to their lvalues --- */
    for (int i = 0; i < as->out_count; i++) {
        if (out_kind[i] != ZC_ASM_OP_OUT_R && out_kind[i] != ZC_ASM_OP_INOUT_R) continue;
        switch (out_width[i]) {
            case 8:  ir_emit_store_byte(c, (uint32_t)out_temp[i], (uint32_t)out_addr[i]); break;
            case 16: ir_emit_store_16(c, (uint32_t)out_temp[i], (uint32_t)out_addr[i]); break;
            case 32: ir_emit_store_32(c, (uint32_t)out_temp[i], (uint32_t)out_addr[i]); break;
            default: ir_emit_store_64(c, (uint32_t)out_temp[i], (uint32_t)out_addr[i]); break;
        }
    }
    c->expr.is_float = 0;
}

