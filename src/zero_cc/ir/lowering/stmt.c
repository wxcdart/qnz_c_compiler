/* AST Lowering - Statement Handlers and Dispatcher */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/a64_var_hfa_lower.h"
#include "zero_cc/ir/lowering/x87_ext80_complex.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/types/types.h"
#include "zero_cc/parser/parser.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/ir/ir_emitter.h"
#include "zero_cc/ir/ir_emit_ops.h"
#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/types/vregs.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/semantic/type.h"
#include "zero_cc/common/arena.h"
#include "zero_cc/ir/abi_classify.h"
#include "zero_cc/ir/label_patcher.h"
#include "zero_cc/ir/lowering/asm_template.h"


void lower_node(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);
int lower_expr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);
static void lower_asm_stmt(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node);

static bool zc_stmt_has_entry(ZeroCCASTArena *arena, ASTRef ref, int depth,
                              bool cases, bool nested_cases) {
again:
    if (!arena || ref == AST_NULL) return false;
    if (depth > 64) return true; /* When unsure, keep the possibly reachable code. */
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return false;
    if (n->tag == NODE_LABEL || (cases && (n->tag == NODE_CASE || n->tag == NODE_DEFAULT))) return true;
    /* A switch inside this subtree can only dispatch to its own cases after
     * control enters the subtree. Named goto labels are still entry points. */
    bool child_cases = cases && (nested_cases || n->tag != NODE_SWITCH);
    if (n->tag != NODE_VLA_DIM_SLOT &&
        zc_stmt_has_entry(arena, n->left, depth + 1, child_cases, nested_cases)) return true;
    if (zc_stmt_has_entry(arena, n->right, depth + 1, child_cases, nested_cases)) return true;
    if ((n->tag == NODE_IF || n->tag == NODE_TERNARY) &&
        zc_stmt_has_entry(arena, (ASTRef)n->aux.alt, depth + 1, cases, nested_cases)) return true;
    if (n->tag == NODE_FOR &&
        (zc_stmt_has_entry(arena, n->aux.step, depth + 1, cases, nested_cases) ||
         zc_stmt_has_entry(arena, (ASTRef)n->aux.alt, depth + 1, cases, nested_cases))) return true;
    ref = n->next; /* siblings iterate: depth counts nesting only */
    goto again;
}

static bool zc_stmt_has_label_or_case(ZeroCCASTArena *arena, ASTRef ref, int depth) {
    return zc_stmt_has_entry(arena, ref, depth, true, true);
}

bool zc_stmt_has_external_entry(ZeroCCASTArena *arena, ASTRef ref) {
    return zc_stmt_has_entry(arena, ref, 0, true, false);
}

static bool zc_stmt_always_terminates(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                      ASTRef ref, int depth) {
    if (!c || !arena || ref == AST_NULL || depth > 64) return false;
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return false;
    switch (n->tag) {
        case NODE_RETURN:
        case NODE_BREAK:
        case NODE_CONTINUE:
        case NODE_GOTO:
            return true;
        case NODE_LABEL:
            return zc_stmt_always_terminates(c, arena, n->left, depth + 1);
        case NODE_BLOCK: {
            ASTRef cur = n->left;
            while (cur != AST_NULL) {
                ZeroCCASTNode *cn = zero_cc_ast_get(arena, cur);
                if (!cn) break;
                if (zc_stmt_always_terminates(c, arena, cur, depth + 1)) {
                    return cn->next == AST_NULL ||
                           !zc_stmt_has_label_or_case(arena, cn->next, depth + 1);
                }
                cur = cn->next;
            }
            return false;
        }
        case NODE_IF: {
            int64_t cond = 0;
            if (zc_ast_const_eval(c, arena, n->left, &cond)) {
                ASTRef taken = cond ? n->right : (ASTRef)n->aux.alt;
                return zc_stmt_always_terminates(c, arena, taken, depth + 1);
            }
            return n->right != AST_NULL && n->aux.alt != AST_NULL &&
                   zc_stmt_always_terminates(c, arena, n->right, depth + 1) &&
                   zc_stmt_always_terminates(c, arena, (ASTRef)n->aux.alt, depth + 1);
        }
        default:
            return false;
    }
}

static bool zc_expr_has_local_addr_depth(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, int depth) {
    if (ref == AST_NULL || depth > 32) return (depth > 32);
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return false;
    if (n->tag == NODE_UNOP && n->aux.op == TK_AMP) return true;
    if (n->tag == NODE_IDENT && n->s.str) {
        ZeroCCSym *sym = zero_cc_find_local(c, n->s.str);
        if (sym && (sym->addr_taken || sym->type.tag == TYPE_ARRAY ||
                    sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION)) {
            return true;
        }
    }
    if (zc_expr_has_local_addr_depth(c, arena, n->left, depth + 1)) return true;
    if (zc_expr_has_local_addr_depth(c, arena, n->right, depth + 1)) return true;
    if (n->tag == NODE_TERNARY && n->aux.alt != AST_NULL) {
        if (zc_expr_has_local_addr_depth(c, arena, (ASTRef)n->aux.alt, depth + 1)) return true;
    }
    return false;
}

static bool zc_expr_has_local_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    return zc_expr_has_local_addr_depth(c, arena, ref, 0);
}

/* Sprint 229 & 234: Tail Call Optimization (TCO) helper for self and sibling tail calls */
static bool zc_try_lower_tail_call(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef call_ref, ZeroCCASTNode *call_node) {
    if (!c || !call_node || c->opts.opt_level < OPT_LEVEL_O1) return false;
    if (c->lowering.inlining.active_depth > 0) return false;
    if (c->lowering.vla.has_runtime_vla) return false;

    ZeroCCFunction *cur_fn = zero_cc_get_current_fn(c);
    /* A callback may still be live inside the callee, and retirement
     * must run in this activation's ordinary epilogue. */
    if (!cur_fn || cur_fn->is_variadic || cur_fn->has_tramp_pool_children) return false;
    if (cur_fn->is_nested && cur_fn->goto_pair_count > 0) return false;
    if (zero_cc_abi_type_uses_sret(c, &cur_fn->return_type)) return false;
    /* A local whose address was taken may be reachable through a pointer
     * that outlives this frame: a self tail call re-enters the body and
     * reinitializes the same slots, and a sibling tail call tears the
     * frame down. Reject both (20000412-2, 20000706-4/-5). */
    for (size_t i = 0; i < c->loc.count; i++)
        if (c->loc.syms[i].addr_taken) return false;
    /* A local array (or a struct/union containing an array member) decays
     * to a pointer without `&` (`u *hp = heap;`, `int *p = s.a;`), so
     * addr_taken stays clear while the pointer can still reach the callee:
     * the frame is gone by then (Sprint 420, pr36339). */
    for (size_t i = 0; i < c->loc.count; i++)
        if (zc_type_contains_array(c, &c->loc.syms[i].type)) return false;

    /* Callee check */
    ZeroCCASTNode *callee = zero_cc_ast_get(arena, call_node->left);
    while (callee && (callee->tag == NODE_UNOP && (callee->aux.op == TK_AMP || callee->aux.op == TK_STAR))) {
        ZeroCCASTNode *inner = zero_cc_ast_get(arena, callee->left);
        if (!inner) break;
        callee = inner;
    }
    if (!callee || callee->tag != NODE_IDENT || !callee->s.str) return false;
    ZeroCCFunction *callee_fn = zero_cc_resolve_callee(c, callee->s.str);
    if (!callee_fn) return false;

    if (callee_fn != cur_fn) {
        /* General Sibling Call Optimization (TCO Phase 2 - Sprint 234) */
        if (strcmp(cur_fn->name, "main") == 0) return false;
        if (callee_fn->is_variadic) return false;
        if (callee_fn->is_ms_abi || cur_fn->is_ms_abi) return false;
        if (zero_cc_abi_type_uses_sret(c, &callee_fn->return_type)) return false;
        if (c->lowering.has_stack_protector) return false;

        /* Aggregate returns refused: materialized into a stack buffer
         * whose address clobbers the return reg (Sprint 567/569, test 68). */
        if (zero_cc_type_is_vector(&cur_fn->return_type) || zero_cc_type_is_vector(&callee_fn->return_type) ||
            zero_cc_type_is_complex(&cur_fn->return_type) || zero_cc_type_is_complex(&callee_fn->return_type) ||
            cur_fn->return_type.tag == TYPE_STRUCT || cur_fn->return_type.tag == TYPE_UNION ||
            callee_fn->return_type.tag == TYPE_STRUCT || callee_fn->return_type.tag == TYPE_UNION) return false;
        /* Return types compatibility */
        if (cur_fn->return_type.tag == TYPE_VOID) {
            /* Allowed: callee result discarded or void */
        } else {
            if (callee_fn->return_type.tag == TYPE_VOID) return false;
            if (cur_fn->return_type.size != callee_fn->return_type.size) return false;
            bool cur_is_fp = (cur_fn->return_type.tag == TYPE_FLOAT || cur_fn->return_type.tag == TYPE_DOUBLE);
            bool cal_is_fp = (callee_fn->return_type.tag == TYPE_FLOAT || callee_fn->return_type.tag == TYPE_DOUBLE);
            if (cur_is_fp != cal_is_fp) return false;
        }

        /* Argument checks: only register-passed scalar arguments (no stack args,
         * no by-value structs/unions/long-double/128-bit/complex that may spill
         * onto the stack and corrupt RSP across the tail jump), and none taking
         * the address of a local variable. */
        size_t arg_count = 0;
        ASTRef arg_ref = call_node->right;
        while (arg_ref != AST_NULL) {
            ZeroCCASTNode *an = zero_cc_ast_get(arena, arg_ref);
            if (!an) break;
            if (zc_expr_has_local_addr(c, arena, arg_ref)) return false;
            arg_count++;
            arg_ref = an->next;
        }
        size_t max_reg_args = zc_target_is_32bit(c) ? 4 : 6;
        if (arg_count > max_reg_args) return false;
        if (arg_count > 0 && (!callee_fn->has_prototype || !callee_fn->param_types || callee_fn->param_count < arg_count)) {
            return false;
        }
        size_t max_scalar_sz = zc_target_is_32bit(c) ? 4 : 8;
        for (size_t pi = 0; pi < arg_count; pi++) {
            ZeroCCType pt = callee_fn->param_types[pi];
            if (pt.tag == TYPE_STRUCT || pt.tag == TYPE_UNION || zero_cc_type_is_vector(&pt) ||
                zero_cc_type_is_complex(&pt) || pt.tag == TYPE_INT128 || pt.tag == TYPE_UINT128 ||
                pt.size > max_scalar_sz) {
                return false;
            }
        }

        size_t before_count = ir_get_count(c);
        uint64_t before_inlines = c->lowering.inlining.inline_count;
        uint32_t val_temp = lower_expr(c, arena, call_ref);
        size_t after_count = ir_get_count(c);

        /* Mark outermost OP_CALL as sibling tail call unless inlined. */
        bool found = false;
        if (c->lowering.inlining.inline_count == before_inlines)
        for (size_t i = after_count; i > before_count; i--) {
            Instr *ins = (Instr*)&ir_get_buffer(c)[i - 1];
            if (ins->op == OP_CALL) {
                ins->alias_group |= ZC_CALL_FLAG_SIBLING;
                /* Drop the widening/copy materializing the FP result
                 * into a model temp: as a plain call (no tail-jump
                 * emitter) that dead write could clobber the FP return
                 * register's low 32 bits. */
                for (size_t j = i; j < after_count; j++) {
                    Instr *post = (Instr*)&ir_get_buffer(c)[j];
                    if (post->op == OP_CVTSS2SD || post->op == OP_FMOV) {
                        post->op = OP_NOP;
                        post->temp_dest = TEMP_NONE;
                        post->temp_src1 = TEMP_NONE;
                        post->temp_src2 = TEMP_NONE;
                    }
                }
                found = true;
                break;
            }
        }
        if (!found) {
            /* The call was inlined. Return through the normal epilogue. */
            if (cur_fn->return_type.tag == TYPE_FLOAT || cur_fn->return_type.tag == TYPE_DOUBLE) {
                /* Float result belongs in the FP return register,
                 * narrowed for a `float` return (not VREG_0). */
                int fv = (int)val_temp;
                if (!c->expr.is_float) fv = zc_emit_int_to_double(c, fv, NULL);
                if (cur_fn->return_type.tag == TYPE_FLOAT)
                    ir_emit_cvttsd2ss(c, (uint32_t)VREG_F0, (uint32_t)fv);
                else if (fv != VREG_F0)
                    ir_emit_fmov(c, (uint32_t)VREG_F0, (uint32_t)fv);
                c->expr.is_float = 1;
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return true;
            }
            if (cur_fn->return_type.tag != TYPE_VOID) {
                if (c->expr.is_float) {
                    ir_emit_fmov(c, VREG_0, val_temp);
                } else {
                    ir_emit_mov_reg(c, VREG_0, val_temp);
                }
            }
            ir_emit_jmp(c, c->lowering.epilogue_label);
            return true;
        }
        return true;
    }

    if (c->lowering.tail_call_entry_label == 0) return false;

    /* Count arguments */
    size_t arg_count = 0;
    ASTRef arg_ref = call_node->right;
    while (arg_ref != AST_NULL) {
        ZeroCCASTNode *an = zero_cc_ast_get(arena, arg_ref);
        if (!an) break;
        arg_count++;
        arg_ref = an->next;
    }
    if (arg_count != cur_fn->param_count) return false;
    if (arg_count > 16) return false;

    /* Check parameters validity for in-place update */
    for (size_t p = 0; p < cur_fn->param_count; p++) {
        if (p >= (size_t)c->loc.count) return false;
        ZeroCCSym *sym = &c->loc.syms[p];
        if (!sym->is_param) return false;
        /* Reject non-local frame slots (caller stack) */
        if (!sym->is_promoted && sym->stack_offset <= 0) return false;
        /* Reject complex, vector, struct, union, 128-bit */
        if (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION ||
            zero_cc_type_is_vector(&sym->type) || zero_cc_type_is_complex(&sym->type) ||
            sym->type.tag == TYPE_INT128 || sym->type.tag == TYPE_UINT128) {
            return false;
        }
        if (zc_target_is_32bit(c) && (sym->type.tag == TYPE_INT64 || sym->type.tag == TYPE_UINT64 || sym->type.size > 4)) {
            return false;
        }
    }

    /* Step 1: Evaluate ALL arguments into temporary virtual registers */
    int arg_temps[16];
    bool arg_is_float[16];
    arg_ref = call_node->right;
    for (size_t i = 0; i < arg_count; i++) {
        ZeroCCASTNode *an = zero_cc_ast_get(arena, arg_ref);
        arg_temps[i] = lower_expr(c, arena, arg_ref);
        arg_is_float[i] = (c->expr.is_float != 0);
        arg_ref = an ? an->next : AST_NULL;
    }

    /* Step 2: Assign evaluated argument values to function parameters */
    for (size_t p = 0; p < arg_count; p++) {
        ZeroCCSym *sym = &c->loc.syms[p];
        bool is_fp = (sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE);
        int val = arg_temps[p];

        if (is_fp) {
            if (!arg_is_float[p]) {
                int fv = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)fv, (uint32_t)val);
                val = fv;
            }
            if (sym->is_promoted) {
                ir_emit_fmov(c, (uint32_t)sym->promoted_vreg, (uint32_t)val);
            } else if (sym->type.tag == TYPE_FLOAT) {
                int addr = zc_alloc_temp(c);
                ir_emit_lea(c, addr, BE(c)->fp_reg, -sym->stack_offset);
                ir_emit_vstoress(c, (uint32_t)addr, (uint32_t)val);
            } else {
                ir_emit_fstore(c, (uint32_t)val, TEMP_NONE, -sym->stack_offset);
            }
        } else {
            if (arg_is_float[p]) {
                if (sym->type.tag == TYPE_BOOL) val = lower_bool_from_double(c, val);
                else {
                    int iv = zc_alloc_temp(c);
                    ir_emit_cvttsd2si(c, (uint32_t)iv, (uint32_t)val);
                    val = iv;
                }
            }
            zero_cc_emit_int_extend(c, val, &sym->type);
            if (sym->is_promoted) {
                ir_emit_mov_reg(c, sym->promoted_vreg, val);
            } else {
                zc_sym_store(c, sym, 0, val);
            }
        }
    }

    /* Step 3: Emit direct jump back to entry label */
    ir_emit_jmp(c, c->lowering.tail_call_entry_label);
    c->expr.is_float = 0;
    return true;
}

void lower_stmt_block(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    c->lowering.vla.block_depth++;

    if (c->lowering.vla.block_depth == 1 && c->lowering.inlining.active_depth == 0) {
        /* Initialize per-VLA saved-SP slots to 0 at function entry so any
         * loop or backward goto re-entering a VLA declaration restores SP
         * to the pre-allocation watermark instead of leaking stack space. */
        int zero_sp = TEMP_NONE;
        for (size_t li = 0; li < c->loc.count; li++) {
            if (c->loc.syms[li].is_vla && c->loc.syms[li].stack_offset >= 16) {
                if (zero_sp == TEMP_NONE) {
                    zero_sp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, zero_sp, 0);
                }
                ir_emit_store(c, zero_sp, BE(c)->fp_reg, -(c->loc.syms[li].stack_offset - 8));
            }
        }
    }

    ASTRef stmt = ref;
    while (stmt != AST_NULL) {
        ZeroCCASTNode *snode = zero_cc_ast_get(arena, stmt);
        if (!snode) break;
        if (snode->tag == NODE_EXPR_STMT && snode->left != AST_NULL) {
            ZeroCCASTNode *enode = zero_cc_ast_get(arena, snode->left);
            if (enode && enode->tag == NODE_CALL) {
                bool is_tail = false;
                ZeroCCASTNode *nxt = (snode->next != AST_NULL) ? zero_cc_ast_get(arena, snode->next) : NULL;
                if (snode->next == AST_NULL) {
                    if (c->lowering.vla.block_depth == 1) is_tail = true;
                } else if (nxt && nxt->tag == NODE_RETURN && nxt->left == AST_NULL) {
                    is_tail = true;
                }
                if (is_tail) {
                    ZeroCCFunction *cfn = zero_cc_get_current_fn(c);
                    if (cfn && cfn->return_type.tag == TYPE_VOID) {
                        if (zc_try_lower_tail_call(c, arena, snode->left, enode)) {
                            if (nxt && nxt->tag == NODE_RETURN) stmt = nxt->next;
                            else break;
                            continue;
                        }
                    }
                }
            }
        }
        lower_node(c, arena, stmt);
        if (c->lto_mode && snode->next != AST_NULL &&
            zc_stmt_always_terminates(c, arena, stmt, 0) &&
            !zc_stmt_has_label_or_case(arena, snode->next, 0)) {
            break;
        }
        stmt = snode->next;
    }

    c->lowering.vla.block_depth--;
}

/* Sprint 135 (inline asm Phase 1): x86-64 fixed-register constraint letters
 * map to hardware register numbers (the LRA index space, matching
 * get_hw_reg_name: 0=rax 1=rcx 2=rdx 3=rbx 4=rsp 5=rbp 6=rsi 7=rdi
 * 8-15=r8-r15). */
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
static void lower_asm_stmt(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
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
        aa.goto_label_names[i] = as->goto_labels[i];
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
                           .imm64 = (int64_t)(intptr_t)as->goto_labels[g],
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

void lower_stmt_expr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
    if (node) {
        (void)lower_expr(c, arena, node->left);  /* Result not used */
    }
}

void lower_stmt_decl(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
    if (!node) return;
    /* GNU variably-modified struct definition: capture the member
     * dimensions NOW - GCC evaluates the dimension expressions when the
     * definition executes, and every later use (runtime sizeof, object
     * allocation, by-value argument size word) reads the captured value
     * (c-torture execute/20041218-2: `n++; sizeof(struct s)` uses the
     * pre-increment dimension). Runs before any size computation in this
     * declaration (VLA local alloc, array-of-VLA-struct alloc). */
    if ((node->flags & NODE_DECL_VLA_STRUCT_DEF)) {
        /* Resolve the defined struct's tag: the declaration's type
         * (through a constant-array chain for `struct s {...} arr[N];`),
         * falling back to s.str (synthetic definition node). */
        const char *def_tag = node->s.str;
        TypeInfo *def_ti = ast_node_get_typeinfo(c, node);
        while (def_ti && (type_is_pointer(def_ti) || type_is_array(def_ti))) {
            def_ti = type_is_pointer(def_ti) ? def_ti->details.pointer.base : def_ti->details.array.base;
        }
        if (def_ti && (def_ti->kind == TYPE_KIND_STRUCT || def_ti->kind == TYPE_KIND_UNION)) {
            if (def_ti->details.record.tag) def_tag = def_ti->details.record.tag;
        }
        if (!def_tag[0]) return;
        ZeroCCType *dreg = zero_cc_find_struct(c, def_tag);
        if (dreg && dreg->is_vla_struct && dreg->members &&
            c->lowering.vla_struct_capture_count < 8) {
            int ndim = 0;
            for (size_t mi = 0; mi < dreg->member_count; mi++)
                if (dreg->members[mi].is_vla && dreg->members[mi].vla_dim) ndim++;
            if (ndim > 0) {
                struct ZeroCCVlaStructCapture *cap =
                    &c->lowering.vla_struct_captures[c->lowering.vla_struct_capture_count];
                snprintf(cap->tag, sizeof(cap->tag), "%s", def_tag);
                cap->count = 0;
                for (size_t mi = 0; mi < dreg->member_count; mi++) {
                    ZeroCCStructMember *m = &dreg->members[mi];
                    if (!m->is_vla || !m->vla_dim) continue;
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    cap->slots[cap->count] = (int32_t)c->loc.stack_frame;
                    cap->count++;
                    ASTRef dim = zero_cc_ast_clone((ZeroCCASTArena *)c->tu_ast_arena,
                                                   (ASTRef)m->vla_dim, arena);
                    int dv = (dim != AST_NULL) ? lower_expr(c, arena, dim) : (int)TEMP_NONE;
                    if (dv == TEMP_NONE) {
                        dv = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, dv, (int32_t)m->vla_elem_size);
                    }
                    ir_emit_store(c, dv, BE(c)->fp_reg, -cap->slots[cap->count - 1]);
                }
                if (cap->count > 0) c->lowering.vla_struct_capture_count++;
            }
        }
    }
    if (node->flags & NODE_DECL_IS_VLA) {
        c->lowering.vla.has_runtime_vla = true;
        c->lowering.vla.vla_count++;

        const char *var = node->s.str;
        ZeroCCSym *sym = lowering_local_sym(c, node, var);
        if (sym && node->right != AST_NULL) {
            /* Invalidate saved-SP watermarks of any lexically-later VLAs so
             * they re-anchor below this VLA's new allocation. */
            size_t self_idx = (size_t)(sym - c->loc.syms);
            int zero_sp = TEMP_NONE;
            for (size_t li = self_idx + 1; li < c->loc.count; li++) {
                if (c->loc.syms[li].is_vla && c->loc.syms[li].stack_offset >= 16) {
                    if (zero_sp == TEMP_NONE) {
                        zero_sp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, zero_sp, 0);
                    }
                    ir_emit_store(c, zero_sp, BE(c)->fp_reg, -(c->loc.syms[li].stack_offset - 8));
                }
            }

            /* 1. Evaluate outermost dimension expression */
            int count_temp = lower_expr(c, arena, node->right);
            if (c->opts.sanitize_vla_bound) {
                int pw = zc_target_is_32bit(c) ? 4 : 8;
                ir_emit(c, (Instr){.op = OP_OVF_TRAP, .temp_dest = (uint32_t)count_temp,
                    .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                    .imm = ZC_OVF_OP_VLA_BOUND, .label_idx = 0, .width = (uint8_t)pw});
            }

            /* 2. Multiply count by element/row size (handling runtime inner VLA dims) */
            int size_temp;
            if (zc_find_vla_struct(&sym->type) != NULL) {
                /* Array of a struct with VLA members: the element size is
                 * runtime (re-laid out with the real dimension). */
                const ZeroCCType *es = zc_find_vla_struct(&sym->type);
                if (es && !es->members && es->struct_name[0]) {
                    ZeroCCType *reg = zero_cc_find_struct(c, es->struct_name);
                    if (reg) es = reg;
                }
                ASTRef sz_ast = zc_vla_struct_size_ast(arena, (ZeroCCASTArena *)c->tu_ast_arena, es, es->struct_name);
                int elem_temp = (sz_ast != AST_NULL) ? lower_expr(c, arena, sz_ast) : count_temp;
                size_temp = zc_alloc_temp(c);
                ir_emit_mul(c, size_temp, count_temp, elem_temp);
            } else if (sym->type.base && sym->type.base->tag == TYPE_ARRAY && sym->type.base->is_vla) {
                const ZeroCCType *leaf = sym->type.base;
                while (leaf && leaf->tag == TYPE_ARRAY && leaf->is_vla) {
                    leaf = leaf->base;
                }
                size_t leaf_sz = (leaf && leaf->size > 0) ? leaf->size : 4;
                int stride_temp = zc_alloc_temp(c);
                ir_emit_mov_imm(c, stride_temp, (int32_t)leaf_sz);
                const ZeroCCType *it = sym->type.base;
                while (it && it->tag == TYPE_ARRAY && it->is_vla) {
                    if (it->vla_dim != 0) {
                        int d_temp = lower_expr(c, arena, (ASTRef)it->vla_dim);
                        if (c->opts.sanitize_vla_bound) {
                            int pw = zc_target_is_32bit(c) ? 4 : 8;
                            ir_emit(c, (Instr){.op = OP_OVF_TRAP, .temp_dest = (uint32_t)d_temp,
                                .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                                .imm = ZC_OVF_OP_VLA_BOUND, .label_idx = 0, .width = (uint8_t)pw});
                        }
                        int prod = zc_alloc_temp(c);
                        ir_emit_mul(c, prod, stride_temp, d_temp);
                        stride_temp = prod;
                    }
                    it = it->base;
                }
                ir_emit_store(c, stride_temp, BE(c)->fp_reg, -(sym->stack_offset - 16));
                size_temp = zc_alloc_temp(c);
                ir_emit_mul(c, size_temp, count_temp, stride_temp);
            } else {
                size_t elem_size = (sym->type.base && sym->type.base->size > 0) ? sym->type.base->size : 4;
                if (elem_size == 1) {
                    size_temp = count_temp;
                } else {
                    int sz_imm = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, sz_imm, (int32_t)elem_size);
                    size_temp = zc_alloc_temp(c);
                    ir_emit_mul(c, size_temp, count_temp, sz_imm);
                }
            }

            /* 2b. C99 6.5.3.4: remember the exact object size in a frame
             * slot so `sizeof` of this VLA local is a runtime value (the
             * value at the declaration, per C99 6.7.6.2). */
            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
            c->loc.stack_frame += 8;
            sym->vla_slot_off = (int32_t)c->loc.stack_frame;
            ir_emit_store(c, size_temp, BE(c)->fp_reg, -sym->vla_slot_off);

            /* 3. Align size to 16 bytes: (size + 15) & ~15 */
            int add15 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, add15, 15);
            int size_p15 = zc_alloc_temp(c);
            ir_emit_add(c, size_p15, size_temp, add15);
            int mask16 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, mask16, -16);
            int aligned_size = zc_alloc_temp(c);
            ir_emit_and(c, aligned_size, size_p15, mask16);

            /* 4. Allocate dynamically on stack via sub rsp, reg (with saved-SP watermark) */
            int vla_ptr = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op = OP_VLA_ALLOC, .temp_dest = vla_ptr,
                               .temp_src1 = aligned_size, .temp_src2 = TEMP_NONE,
                               .imm = -(sym->stack_offset - 8), .label_idx = 0});

            /* 5. Store the buffer pointer in the local variable's stack slot */
            ir_emit_store(c, vla_ptr, BE(c)->fp_reg, -sym->stack_offset);
        }
        return;
    }
    /* Sprint 99: GNU `__label__ x;` - initialize the slot with the address
     * of the label named x (exactly &&x), so computed gotos through x
     * work. No initializer expression follows the declaration. */
    if (node->left == AST_NULL && node->s.str) {
        ZeroCCSym *lsym = lowering_local_sym(c, node, node->s.str);
        if (lsym && lsym->is_label_value) {
            uint16_t lbl = get_or_create_user_ir_label(c, node->s.str);
            int addr_temp = zc_alloc_temp(c);
            ir_emit_lea_label(c, (uint32_t)addr_temp, lbl);
            ir_emit_store(c, addr_temp, BE(c)->fp_reg, -lsym->stack_offset);
            c->expr.is_float = 0;
            return;
        }
    }
    /* GNU: a local of struct/union type with VLA members (no array VLA
     * dimension on the object itself - that is the NODE_DECL_IS_VLA path
     * above): runtime-sized object, allocated like a VLA local. */
    {
        ZeroCCSym *vls = lowering_local_sym(c, node, node->s.str);
        if (vls && zc_type_is_vla_struct_obj(&vls->type)) {
            if (node->left != AST_NULL) {
                diag_report_error_at_token(c,
                    "variable-sized object may not be initialized except with an empty initializer");
                return;
            }
            c->lowering.vla.has_runtime_vla = true;
            c->lowering.vla.vla_count++;

            /* Invalidate saved-SP watermarks of any lexically-later VLAs.
             * (Same pattern as the NODE_DECL_IS_VLA block above.) */
            size_t self_idx = (size_t)(vls - c->loc.syms);
            int zero_sp = TEMP_NONE;
            for (size_t li = self_idx + 1; li < c->loc.count; li++) {
                if (c->loc.syms[li].is_vla && c->loc.syms[li].stack_offset >= 16) {
                    if (zero_sp == TEMP_NONE) {
                        zero_sp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, zero_sp, 0);
                    }
                    ir_emit_store(c, zero_sp, BE(c)->fp_reg, -(c->loc.syms[li].stack_offset - 8));
                }
            }

            /* Runtime size slot (C99 6.7.6.2 / sizeof at runtime). */
            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
            c->loc.stack_frame += 8;
            vls->vla_slot_off = (int32_t)c->loc.stack_frame;

            const ZeroCCType *vs = zc_find_vla_struct(&vls->type);
            if (vs && !vs->members && vs->struct_name[0]) {
                ZeroCCType *reg = zero_cc_find_struct(c, vs->struct_name);
                if (reg) vs = reg; /* TypeInfo round-trip drops the member table */
            }
            ASTRef sz_ast = zc_vla_struct_size_ast(arena, (ZeroCCASTArena *)c->tu_ast_arena, vs, vs->struct_name);
            int size_temp = (sz_ast != AST_NULL) ? lower_expr(c, arena, sz_ast) : -1;
            if (size_temp < 0) {
                size_temp = zc_alloc_temp(c);
                ir_emit_mov_imm(c, size_temp, (int32_t)vs->size);
            }
            /* Constant array of VLA structs: multiply by the element count. */
            if (vls->type.tag == TYPE_ARRAY && vls->type.base && vls->type.base->size > 0) {
                size_t cnt = vls->type.size / vls->type.base->size;
                if (cnt > 1) {
                    int k = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, k, (int32_t)cnt);
                    int t2 = zc_alloc_temp(c);
                    ir_emit_mul(c, t2, size_temp, k);
                    size_temp = t2;
                }
            }

            ir_emit_store(c, size_temp, BE(c)->fp_reg, -vls->vla_slot_off);

            /* Align size to 16 bytes: (size + 15) & ~15 */
            int add15 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, add15, 15);
            int size_p15 = zc_alloc_temp(c);
            ir_emit_add(c, size_p15, size_temp, add15);
            int mask16 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, mask16, -16);
            int aligned_size = zc_alloc_temp(c);
            ir_emit_and(c, aligned_size, size_p15, mask16);

            int vla_ptr = zc_alloc_temp(c);
            ir_emit(c, (Instr){.op = OP_VLA_ALLOC, .temp_dest = vla_ptr,
                               .temp_src1 = aligned_size, .temp_src2 = TEMP_NONE,
                               .imm = -(vls->stack_offset - 8), .label_idx = 0});

            ir_emit_store(c, vla_ptr, BE(c)->fp_reg, -vls->stack_offset);
            c->expr.is_float = 0;
            return;
        }
    }
    if (node->left != AST_NULL) {
        /* C11 6.7.9: a string literal initializing a local char array.
         * Zero-fill the whole slot, then store the literal's bytes (all
         * compile-time constants) as byte immediates; the generic path
         * below would lower the literal to its rodata pointer and store
         * the pointer value into the array.  Mirrors the NODE_COMPOUND_LIT
         * zero-fill / width-chunk pattern. */
        ZeroCCASTNode *str_init_node = zero_cc_ast_get(arena, node->left);
        ZeroCCSym *str_sym = lowering_local_sym(c, node, node->s.str);
        if (str_init_node && str_init_node->tag == NODE_STRING && str_init_node->s.str &&
            str_sym && str_sym->type.tag == TYPE_ARRAY && str_sym->type.base &&
            ((str_sym->type.base->tag == TYPE_INT8 || str_sym->type.base->tag == TYPE_UINT8) ||
             zc_matches_string_units(str_sym->type.base->tag, zc_ast_string_width(str_init_node)))) {
            size_t term_sz = zc_ast_string_width(str_init_node);
            const char *lit = str_init_node->s.str;
            size_t total_size = str_sym->type.size;
            size_t copy_len = str_init_node->s_len; /* the zero-fill supplies the terminator */
            if (copy_len > total_size) copy_len = total_size; /* C11 6.7.9p12: truncate */
            int zero_temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, zero_temp, 0);
            size_t zoff = 0;
            while (zoff < total_size) {
                size_t chunk = total_size - zoff;
                if (chunk >= 8 && !zc_target_is_32bit(c)) chunk = 8;
                else if (chunk >= 4) chunk = 4;
                else if (chunk >= 2) chunk = 2;
                else chunk = 1;
                int32_t store_offset = -(str_sym->stack_offset - (int32_t)zoff);
                if (chunk == 8) {
                    ir_emit_store(c, zero_temp, BE(c)->fp_reg, store_offset);
                } else {
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, store_offset);
                    if (chunk == 4) {
                        ir_emit_store_32(c, zero_temp, addr_temp);
                    } else if (chunk == 2) {
                        ir_emit_store_16(c, zero_temp, addr_temp);
                    } else {
                        ir_emit_store_byte(c, zero_temp, addr_temp);
                    }
                }
                zoff += chunk;
            }
            if (term_sz == 4) {
                size_t n_words = str_init_node->s_len / 4;
                for (size_t i = 0; i < n_words && (i + 1) * 4 <= total_size; i++) {
                    uint32_t wval = 0;
                    memcpy(&wval, lit + i * 4, 4);
                    int val_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, val_temp, (int32_t)wval);
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, -(int32_t)(str_sym->stack_offset - (int32_t)(i * 4)));
                    ir_emit_store_32(c, val_temp, addr_temp);
                }
            } else {
                for (size_t i = 0; i < copy_len; i++) {
                    int val_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, val_temp, (int32_t)(unsigned char)lit[i]);
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, -(int32_t)(str_sym->stack_offset - (int32_t)i));
                    ir_emit_store_byte(c, val_temp, addr_temp);
                }
            }
            c->expr.is_float = 0;
            return;
        }
        const char *var = node->s.str;
        ZeroCCSym *sym = lowering_local_sym(c, node, var);
        if (sym && zc_zt_is_ext80_complex(c, &sym->type)) {
            int value = zc_ext80_complex_operand(c, arena, node->left);
            zc_emit_mem_copy(c, value, zc_sym_addr(c, sym, 0), 32);
            c->expr.is_float = 0;
            return;
        }
        if (sym && zc_zt_is_ext80(c, &sym->type)) {
            int value = zc_ext80_exp_operand(c, arena, node->left);
            zc_ext80_exp_copy(c, zc_sym_addr(c, sym, 0), value);
            c->expr.is_float = 0;
            return;
        }
        if (sym && zc_target_is_32bit(c) &&
            (sym->type.tag == TYPE_INT64 || sym->type.tag == TYPE_UINT64)) {
            /* Sprint 170 (rv32 i64) / AArch32: 64-bit local declaration initializer. */
            int val = zc_operand_to64(c, arena, node->left);
            zc_sym_store64(c, sym, 0, val);
            c->expr.is_float = 0;
            c->expr.is_64 = 1;
            return;
        }
        int result_temp = lower_expr(c, arena, node->left);
        int result_is128 = c->expr.is_128, result_is64 = c->expr.is_64, result_is_float = c->expr.is_float;  /* Sprint 109 */
        if (sym && !sym->type.is_complex && !sym->type.is_decimal && !zc_zt_is_quad(c, &sym->type) &&
            zc_ext80_exp_type(c, zc_ext80_exp_typeof(c, arena, node->left))) {
            result_temp = zc_ext80_exp_to_zt(c, result_temp, &sym->type);
            result_is_float = c->expr.is_float;
            result_is128 = c->expr.is_128;
        }
        if (sym && !zero_cc_type_is_complex(&sym->type) && node->left != AST_NULL) {
            /* Complex source, scalar local: convert before the cascade
             * reads the object's address as the value. */
            ZeroCCASTNode *init_nc = zero_cc_ast_get(arena, node->left);
            TypeInfo *init_tic = init_nc ? ast_node_get_typeinfo(c, init_nc) : NULL;
            if (init_tic && init_tic->kind == TYPE_KIND_COMPLEX) {
                result_temp = zc_complex_to_scalar(c, result_temp, init_tic,
                    sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE,
                    sym->type.tag == TYPE_BOOL, sym->type.size,
                    zero_cc_type_is_unsigned(&sym->type));
                result_is128 = 0;
            }
        }
        if (zc_f128_active(c) && sym && !zc_zt_is_quad(c, &sym->type) &&
            !zero_cc_type_is_complex(&sym->type) && node->left != AST_NULL) {
            /* Quad source, non-quad local: convert the address-form
             * object to the declared type's value form before the
             * target-keyed cascade below (which would otherwise read
             * the object's address as the value). */
            ZeroCCASTNode *init_nq = zero_cc_ast_get(arena, node->left);
            TypeInfo *init_tiq = init_nq ? ast_node_get_typeinfo(c, init_nq) : NULL;
            if (zc_ti_is_quad(c, init_tiq)) {
                result_temp = zc_f128_convert_from_zt(c, result_temp, &sym->type);
                result_is128 = 0;
            }
        }
        if (zc_dec_active(c) && sym && !sym->type.is_decimal &&
            !zero_cc_type_is_complex(&sym->type) && node->left != AST_NULL) {
            /* Decimal source, non-decimal local: convert the BID value
             * to the declared type's value form before the cascade. */
            ZeroCCASTNode *init_nd = zero_cc_ast_get(arena, node->left);
            TypeInfo *init_tid = init_nd ? ast_node_get_typeinfo(c, init_nd) : NULL;
            int sw = zc_dec_width_ti(init_tid);
            if (sw) {
                result_temp = zc_dec_to_value_zt(c, result_temp, sw, &sym->type);
                result_is128 = 0;
            }
        }
        if (sym) {
            /* Sprint 225 Devirtualization: track function target name for function pointer locals */
            if (node->left != AST_NULL) {
                ZeroCCASTNode *init_n = zero_cc_ast_get(arena, node->left);
                while (init_n && (init_n->tag == NODE_UNOP && (init_n->aux.op == TK_AMP || init_n->aux.op == TK_STAR))) {
                    init_n = zero_cc_ast_get(arena, init_n->left);
                }
                if (init_n && init_n->tag == NODE_IDENT && init_n->s.str) {
                    const char *target_cand = init_n->s.str;
                    if (zero_cc_resolve_callee(c, target_cand)) {
                        snprintf(sym->fn_target_name, sizeof(sym->fn_target_name), "%s", target_cand);
                    } else {
                        ZeroCCSym *asym = zero_cc_find_local(c, target_cand);
                        if (asym && asym->fn_target_name[0]) {
                            snprintf(sym->fn_target_name, sizeof(sym->fn_target_name), "%s", asym->fn_target_name);
                        } else if (c->lowering.inlining.active_depth > 0) {
                            for (int ap = 0; ap < c->lowering.inlining.param_count; ap++) {
                                if (c->lowering.inlining.param_names[ap] &&
                                    strcmp(target_cand, c->lowering.inlining.param_names[ap]) == 0 &&
                                    c->lowering.inlining.param_fn_target[ap]) {
                                    snprintf(sym->fn_target_name, sizeof(sym->fn_target_name), "%s", c->lowering.inlining.param_fn_target[ap]);
                                    break;
                                }
                            }
                        }
                    }
                }
            }
            /* C99 complex local initializer: the RHS is either an
             * address-form complex object (binop/call/ident) or a scalar
             * value (converted to (val, 0)). */
            if (zero_cc_type_is_complex(&sym->type)) {
                size_t cesz = (sym->type.base && sym->type.base->size > 0) ? sym->type.base->size : 8;
                int c_half = zc_cx_elem_half_zt(sym->type.base);
                bool is_elem_fp = sym->type.base && zc_cx_elem_fp_zt(sym->type.base);
                if (is_elem_fp && c_half == 0 && cesz != 4 && cesz != 8 && cesz != 16) cesz = 8; /* LD stride 16 */
                int32_t soff = -sym->stack_offset;
                /* Brace initializer (`z = { re, im }`): the compound-lit
                 * lowering already zeroed the object and stamped both
                 * halves in place - nothing more to do. Sprint 973: only
                 * when the literal's owning local IS this decl (aux.step
                 * identity, as below); a distinct compound literal
                 * (`z = (double _Complex){3}`) is an address-form RHS
                 * the generic copy below must read. */
                if (node->left != AST_NULL) {
                    ZeroCCASTNode *init_node_cx = zero_cc_ast_get(arena, node->left);
                    if (init_node_cx && init_node_cx->tag == NODE_COMPOUND_LIT &&
                        lowering_local_sym(c, init_node_cx, NULL) == sym) {
                        c->expr.is_float = 0;
                        return;
                    }
                }
                ZeroCCASTNode *rhs_n = (node->left != AST_NULL) ? zero_cc_ast_get(arena, node->left) : NULL;
                TypeInfo *r_ti = rhs_n ? ast_node_get_typeinfo(c, rhs_n) : NULL;
                bool rhs_is_cx = (r_ti && r_ti->kind == TYPE_KIND_COMPLEX);
                const TypeInfo *r_el = (rhs_is_cx && r_ti->details.array.base) ? r_ti->details.array.base : NULL;
                const ZeroCCType *r_zt = NULL;
                if (!rhs_is_cx && rhs_n && rhs_n->tag == NODE_IDENT) {
                    ZeroCCSym *rs = zero_cc_find_local(c, rhs_n->s.str);
                    if (rs && zero_cc_type_is_complex(&rs->type)) { r_zt = rs->type.base; rhs_is_cx = true; }
                    else {
                        ZeroCCGlobalVar *rg = find_global_var(c, rhs_n->s.str);
                        if (rg && zero_cc_type_is_complex(&rg->type)) { r_zt = rg->type.base; rhs_is_cx = true; }
                    }
                }
                int r_half = r_el ? zc_cx_elem_half_ti(r_el) : zc_cx_elem_half_zt(r_zt);
                bool r_is_fp = r_el ? zc_cx_elem_fp_ti(r_el) :
                               (r_zt ? zc_cx_elem_fp_zt(r_zt) : true);
                size_t r_esz = r_el ? type_size(r_el) : (r_zt ? r_zt->size : 8);
                if (r_esz == 0) r_esz = 8;
                if (r_is_fp && r_half == 0 && r_esz != 4 && r_esz != 8 && r_esz != 16) r_esz = 8; /* LD stride 16 */

                int rh = zc_alloc_temp(c), li = zc_alloc_temp(c);
                if (rhs_is_cx) {
                    if (r_is_fp) {
                        int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)r_esz);
                        int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, result_temp, o2);
                        rh = zc_cx_load_fp_part(c, result_temp, r_esz, r_half);
                        li = zc_cx_load_fp_part(c, a2, r_esz, r_half);
                    } else {
                        int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)r_esz);
                        int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, result_temp, o2);
                        if (r_esz == 1) { ir_emit_load_byte(c, rh, result_temp); ir_emit_load_byte(c, li, a2); }
                        else if (r_esz == 2) { ir_emit_load_16(c, rh, result_temp); ir_emit_load_16(c, li, a2); }
                        else if (r_esz == 4) { ir_emit_load_32(c, rh, result_temp); ir_emit_load_32(c, li, a2); }
                        else { ir_emit_deref(c, rh, result_temp); ir_emit_deref(c, li, a2); }
                        if (r_el) { lower_extend_narrow(c, rh, r_el); lower_extend_narrow(c, li, r_el); }
                        else if (r_zt) { lower_assign_conv_zt(c, rh, r_zt); lower_assign_conv_zt(c, li, r_zt); }
                        else if (r_esz < 8) { ir_emit_sext(c, rh, (int)r_esz); ir_emit_sext(c, li, (int)r_esz); }
                    }
                } else {
                    /* Scalar RHS: (val, 0) */
                    if (c->expr.is_float) {
                        r_is_fp = true;
                        rh = result_temp;
                        li = zc_alloc_temp(c);
                        ir_emit_fmov_imm(c, (uint32_t)li, (int64_t)zc_rodata_double_offset(c, 0.0));
                    } else {
                        r_is_fp = false;
                        rh = result_temp;
                        li = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, li, 0);
                    }
                }

                /* Convert (rh, li) from (r_is_fp, r_esz) to (is_elem_fp, cesz) */
                if (r_is_fp && !is_elem_fp) {
                    int irh = zc_alloc_temp(c);
                    ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = irh,
                                       .temp_src1 = rh, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                    int ili = zc_alloc_temp(c);
                    ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = ili,
                                       .temp_src1 = li, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                    rh = irh;
                    li = ili;
                } else if (!r_is_fp && is_elem_fp) {
                    int frh = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)frh, (uint32_t)rh);
                    int fli = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)fli, (uint32_t)li);
                    rh = frh;
                    li = fli;
                } else if (!r_is_fp && !is_elem_fp) {
                    if (sym->type.base) lower_assign_conv_zt(c, rh, sym->type.base);
                    if (sym->type.base) lower_assign_conv_zt(c, li, sym->type.base);
                }

                /* Store (rh, li) to destination */
                if (is_elem_fp) {
                    int a1 = zc_alloc_temp(c);
                    ir_emit_lea(c, a1, BE(c)->fp_reg, soff);
                    int a1b = zc_alloc_temp(c);
                    ir_emit_lea(c, a1b, BE(c)->fp_reg, soff + (int)cesz);
                    zc_cx_store_fp_part(c, a1, rh, cesz, c_half);
                    zc_cx_store_fp_part(c, a1b, li, cesz, c_half);
                } else {
                    int sa = zc_alloc_temp(c);
                    ir_emit_lea(c, sa, BE(c)->fp_reg, soff);
                    int sa2 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, sa2, (int)cesz);
                    int sa3 = zc_alloc_temp(c);
                    ir_emit_add(c, sa3, sa, sa2);
                    if (cesz == 1) { ir_emit_store_byte(c, rh, sa); ir_emit_store_byte(c, li, sa3); }
                    else if (cesz == 2) { ir_emit_store_16(c, rh, sa); ir_emit_store_16(c, li, sa3); }
                    else if (cesz == 4) { ir_emit_store_32(c, rh, sa); ir_emit_store_32(c, li, sa3); }
                    else { ir_emit_store_64(c, rh, sa); ir_emit_store_64(c, li, sa3); }
                }
                c->expr.is_float = 0;
                return;
            }
            if (zc_zt_is_quad(c, &sym->type)) {
                /* __float128 scalar initializer (quad model): convert
                 * the initializer to an address-form quad object and
                 * copy its 16 bytes into the local's slot. */
                ZeroCCASTNode *init_n = zero_cc_ast_get(arena, node->left);
                TypeInfo *init_ti = init_n ? ast_node_get_typeinfo(c, init_n) : NULL;
                int val_addr = zc_f128_convert_temp(c, result_temp, init_ti);
                int dst = zc_alloc_temp(c);
                ir_emit_lea(c, (uint32_t)dst, BE(c)->fp_reg, -sym->stack_offset);
                int t128 = zc_alloc_temp(c);
                ir_emit_load128(c, t128, val_addr);
                ir_emit_store128(c, t128, dst);
                c->expr.is_float = 0;
                return;
            }
            if (sym->type.is_decimal && zc_dec_active(c)) {
                /* Decimal scalar initializer: convert the initializer
                 * to the width's value form and store its bits into
                 * the local's slot. */
                ZeroCCASTNode *init_n = zero_cc_ast_get(arena, node->left);
                TypeInfo *init_ti = init_n ? ast_node_get_typeinfo(c, init_n) : NULL;
                int dw = zc_dec_width_zt(&sym->type);
                int val = zc_dec_from_value(c, result_temp, init_ti, dw);
                int dst = zc_alloc_temp(c);
                ir_emit_lea(c, (uint32_t)dst, BE(c)->fp_reg, -sym->stack_offset);
                if (dw == 32) ir_emit_store_32(c, (uint32_t)val, (uint32_t)dst);
                else if (dw == 64) ir_emit_vstoresd(c, (uint32_t)dst, (uint32_t)val);
                else {
                    int t128 = zc_alloc_temp(c);
                    ir_emit_load128(c, t128, val);
                    ir_emit_store128(c, t128, dst);
                }
                c->expr.is_float = 0;
                return;
            }
            if (sym->type.is_half && sym->type.size == 2) {
                int hb = zc_a32_reuse_half_store_bits(c, arena, node->left, result_temp);
                if (hb == TEMP_NONE) {
                    int hv = result_temp;
                    if (!c->expr.is_float) {
                        hv = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)hv, (uint32_t)result_temp);
                    }
                    hb = zc_alloc_temp(c);
                    zc_emit_cvtd2h(c, (uint32_t)hb, (uint32_t)hv);
                }
                int ha = zc_alloc_temp(c);
                ir_emit_lea(c, ha, BE(c)->fp_reg, -sym->stack_offset);
                ir_emit_store_16(c, (uint32_t)hb, (uint32_t)ha);
                c->expr.is_float = 0;
                return;
            }
            if (sym->type.is_bf16 && sym->type.size == 2) {
                /* __bf16 scalar initializer: convert to bfloat16 bits. */
                int hv = result_temp;
                if (!c->expr.is_float) {
                    hv = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)hv, (uint32_t)result_temp);
                }
                int hb = zc_alloc_temp(c);
                zc_emit_cvtd2bf(c, (uint32_t)hb, (uint32_t)hv);
                int ha = zc_alloc_temp(c);
                ir_emit_lea(c, ha, BE(c)->fp_reg, -sym->stack_offset);
                ir_emit_store_16(c, (uint32_t)hb, (uint32_t)ha);
                c->expr.is_float = 0;
                return;
            }
            bool target_is_float = (sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE);
            if (target_is_float) {
                int float_temp = result_temp;
                if (!c->expr.is_float) {
                    /* Convert int to float via IR */
                    float_temp = zc_alloc_temp(c);
                    float_temp = zc_emit_int_to_double_node(c, arena, node->left, result_temp, sym->type.tag == TYPE_FLOAT);
                }
                /* Float assignment: store via IR */
                if (sym->type.tag == TYPE_FLOAT) {
                    int addr = zc_alloc_temp(c);
                    ir_emit_lea(c, addr, BE(c)->fp_reg, -sym->stack_offset);
                    ir_emit_vstoress(c, (uint32_t)addr, (uint32_t)float_temp);
                } else {
                    ir_emit_fstore(c, (uint32_t)float_temp, TEMP_NONE, -sym->stack_offset);
                }
                c->expr.is_float = 1;
                return;
            } else {
                if (c->expr.is_float) {
                    /* Convert float to int via IR (float -> _Bool is
                     * value != 0.0, not a truncating conversion) */
                    int int_temp;
                    if (sym->type.tag == TYPE_INT128 || sym->type.tag == TYPE_UINT128) {
                        int v128 = zc_emit_fp_to_i128(c, result_temp, sym->type.tag == TYPE_UINT128);
                        int dst128 = zc_alloc_temp(c); ir_emit_lea(c, dst128, BE(c)->fp_reg, -sym->stack_offset);
                        if (zc_target_is_32bit(c)) zc_w32_i128_copy(c, dst128, v128); else ir_emit_store128(c, v128, dst128);
                        c->expr.is_float = 0; return;
                    }
                    if (sym->type.tag == TYPE_BOOL) int_temp = lower_bool_from_double(c, result_temp);
                    else {
                        int_temp = zc_alloc_temp(c);
                        ir_emit_cvttsd2si(c, (uint32_t)int_temp, (uint32_t)result_temp);
                    }
                    ir_emit_store(c, (uint32_t)int_temp, BE(c)->fp_reg, -sym->stack_offset);
                    c->expr.is_float = 0;
                    return;
                } else {
                    /* If initializer was a brace initializer storing directly to sym in-place, don't overwrite */
                    ZeroCCASTNode *init_node = zero_cc_ast_get(arena, node->left);
                    /* The compound literal's owning local is identified by
                     * aux.step (an index into c->loc.syms), NOT by s.str: s.str
                     * borrows a pointer into the realloc-able c->loc.syms table,
                     * which dangles once the table grows (fuzz seed 20261121:
                     * segfault in this strcmp - local_count reset per function
                     * makes the index the only stable identity). */
                    bool is_inplace_brace_init = (init_node && init_node->tag == NODE_COMPOUND_LIT &&
                                                  init_node->aux.step != 0 &&
                                                  (size_t)(init_node->aux.step - 1) < c->loc.count &&
                                                  &c->loc.syms[init_node->aux.step - 1] == sym);
                    if (!zero_cc_type_is_array(&sym->type) || !init_node || init_node->tag != NODE_COMPOUND_LIT) {
                        ZeroCCSym *src_sym = (init_node && init_node->tag == NODE_IDENT) ? zero_cc_find_local(c, init_node->s.str) : NULL;
                        if (zero_cc_type_is_struct_or_union(&sym->type) && sym->type.size > 16) {
                            if (!is_inplace_brace_init) {
                                int num_chunks = (sym->type.size + 7) / 8;
                                if (src_sym && zero_cc_type_is_struct_or_union(&src_sym->type)) {
                                    /* Sprint 424: ir_emit_load/store move one pointer-sized word,
                                     * so chunk by 4 bytes on 32-bit targets (8-byte chunks left
                                     * every odd word unwritten on riscv32/aarch32). */
                                    const size_t csz = zc_target_is_32bit(c) ? 4 : 8;
                                    num_chunks = (int)((sym->type.size + csz - 1) / csz);
                                    for (int i = 0; i < num_chunks; i++) {
                                        size_t rem = sym->type.size - (size_t)i * csz;
                                        if (rem >= csz) {
                                            int chunk_temp = zc_alloc_temp(c);
                                            zc_sym_load(c, src_sym, (int)(i * csz), chunk_temp); /* Sprint 780: data-section statics */
                                            ir_emit_store(c, chunk_temp, BE(c)->fp_reg, -(sym->stack_offset - (int)(i * csz)));
                                        } else {
                                            /* Tail chunk (rem 1..7): copy exactly
                                             * rem bytes - a fixed 8-byte chunk
                                             * overwrites the bytes adjacent to
                                             * the destination slot (c-torture
                                             * execute/va-arg-22). */
                                            int tail_a = zc_sym_addr(c, src_sym, (int)(i * csz));
                                            int dst_a = zc_alloc_temp(c);
                                            ir_emit_lea(c, dst_a, BE(c)->fp_reg, -(sym->stack_offset - (int)(i * csz)));
                                            for (size_t b = 0; b < rem; b++) {
                                                int bv = zc_alloc_temp(c);
                                                int sa = tail_a, da = dst_a;
                                                if (b) {
                                                    int t = zc_alloc_temp(c);
                                                    ir_emit_mov_imm(c, t, (int)b);
                                                    sa = zc_alloc_temp(c);
                                                    ir_emit_add(c, sa, tail_a, t);
                                                    int t2 = zc_alloc_temp(c);
                                                    ir_emit_mov_imm(c, t2, (int)b);
                                                    da = zc_alloc_temp(c);
                                                    ir_emit_add(c, da, dst_a, t2);
                                                }
                                                ir_emit_load_byte(c, bv, sa);
                                                ir_emit_store_byte(c, bv, da);
                                            }
                                        }
                                    }
                                } else {
                                    /* System V AMD64 ABI: sret buffer pointer in result_temp.
                                     * Spill result_temp to a stack slot so offset additions don't clobber it.
                                     * Copy chunks from [result_temp + i*8] to local stack -(sym->stack_offset - i*8) */
                                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                                    c->loc.stack_frame += 8;
                                    int32_t buf_ptr_off = c->loc.stack_frame;
                                    ir_emit_store(c, result_temp, BE(c)->fp_reg, -buf_ptr_off);

                                    /* Sprint 428: chunk by the target word (8-byte chunks left odd words unwritten on 32-bit). */
                                    const size_t wcsz = zc_target_is_32bit(c) ? 4 : 8;
                                    num_chunks = (int)((sym->type.size + wcsz - 1) / wcsz);
                                    for (int i = 0; i < num_chunks; i++) {
                                        size_t rem = sym->type.size - (size_t)i * wcsz;
                                        int chunk_temp = zc_alloc_temp(c);
                                        int addr_temp;
                                        if (i == 0) {
                                            addr_temp = zc_alloc_temp(c);
                                            ir_emit_load(c, addr_temp, BE(c)->fp_reg, -buf_ptr_off);
                                        } else {
                                            int base_temp = zc_alloc_temp(c);
                                            ir_emit_load(c, base_temp, BE(c)->fp_reg, -buf_ptr_off);
                                            int off_temp = zc_alloc_temp(c);
                                            ir_emit_mov_imm(c, off_temp, (int)(i * wcsz));
                                            addr_temp = zc_alloc_temp(c);
                                            ir_emit_add(c, addr_temp, base_temp, off_temp);
                                        }
                                        int32_t dst_off = -(sym->stack_offset - (int)(i * wcsz));
                                        if (rem >= wcsz) {
                                            ir_emit_deref(c, chunk_temp, addr_temp);
                                            ir_emit_store(c, chunk_temp, BE(c)->fp_reg, dst_off);
                                        } else if (rem == 4) {
                                            ir_emit_load_32(c, chunk_temp, addr_temp);
                                            int dst_addr = zc_alloc_temp(c);
                                            ir_emit_lea(c, dst_addr, TEMP_NONE, dst_off);
                                            ir_emit_store_32(c, chunk_temp, dst_addr);
                                        } else if (rem == 2) {
                                            ir_emit_load_16(c, chunk_temp, addr_temp);
                                            int dst_addr = zc_alloc_temp(c);
                                            ir_emit_lea(c, dst_addr, TEMP_NONE, dst_off);
                                            ir_emit_store_16(c, chunk_temp, dst_addr);
                                        } else if (rem == 1) {
                                            ir_emit_load_byte(c, chunk_temp, addr_temp);
                                            int dst_addr = zc_alloc_temp(c);
                                            ir_emit_lea(c, dst_addr, TEMP_NONE, dst_off);
                                            ir_emit_store_byte(c, chunk_temp, dst_addr);
                                        } else {
                                            /* Tail of 3,5,6,7 bytes: byte-by-byte -
                                             * a single narrow load/store drops
                                             * the extra bytes (c-torture
                                             * execute/va-arg-22: `A35 c = *p;`
                                             * lost the 35th byte). */
                                            for (size_t b = 0; b < rem; b++) {
                                                int bv = zc_alloc_temp(c);
                                                int sa = addr_temp;
                                                if (b) {
                                                    int t = zc_alloc_temp(c);
                                                    ir_emit_mov_imm(c, t, (int)b);
                                                    sa = zc_alloc_temp(c);
                                                    ir_emit_add(c, sa, addr_temp, t);
                                                }
                                                ir_emit_load_byte(c, bv, sa);
                                                int dst_addr = zc_alloc_temp(c);
                                                ir_emit_lea(c, dst_addr, TEMP_NONE, dst_off);
                                                int da = dst_addr;
                                                if (b) {
                                                    int t = zc_alloc_temp(c);
                                                    ir_emit_mov_imm(c, t, (int)b);
                                                    da = zc_alloc_temp(c);
                                                    ir_emit_add(c, da, dst_addr, t);
                                                }
                                                ir_emit_store_byte(c, bv, da);
                                            }
                                        }
                                    }
                                }
                            }
                        } else if (zero_cc_type_is_struct_or_union(&sym->type) &&
                                   is_inplace_brace_init) {
                            /* Struct/union already initialized in-place by brace initializer */
                        } else if (zero_cc_type_is_vector(&sym->type)) {
                            /* GNU vector declaration initializer. The RHS form:
                             *  - NODE_CALL: value in the VREG_0/VREG_2 pair;
                             *  - vector local ident: value in its frame slot;
                             *  - anything else (in-place brace init, binop
                             *    temp, compound literal, deref): ADDRESS of
                             *    a vector object. Copy 8-byte chunks into
                             *    the new slot. */
                            if (is_inplace_brace_init) {
                                /* Already initialized in place. */
                            } else {
                                const int vcsz = zc_target_is_32bit(c) ? 4 : 8; int num_chunks = (int)((sym->type.size + vcsz - 1) / vcsz);
                                ZeroCCASTNode *lnode = zero_cc_ast_get(arena, node->left);
                                ZeroCCSym *src_sym = (lnode && lnode->tag == NODE_IDENT) ? zero_cc_find_local(c, lnode->s.str) : NULL;
                                bool src_is_vec_ident = src_sym && src_sym->type.tag == TYPE_USER_0 &&
                                                        zero_cc_type_is_vector(&src_sym->type);
                                /* A by-value call result is already
                                 * materialized into a stack object; its
                                 * result_temp is the object's ADDRESS, so
                                 * it falls into the generic address form. */
                                for (int i = 0; i < num_chunks; i++) {
                                    int ch_val = zc_alloc_temp(c);
                                    if (src_is_vec_ident) {
                                        if (src_sym->is_promoted) {
                                            ch_val = src_sym->promoted_vreg;  /* 8B single-reg */
                                        } else {
                                            zc_sym_load(c, src_sym, i * vcsz, ch_val); /* Sprint 780 */
                                        }
                                    } else {
                                        if (i == 0) {
                                            ir_emit_deref(c, ch_val, result_temp);
                                        } else {
                                            int o8 = zc_alloc_temp(c);
                                            ir_emit_mov_imm(c, o8, i * vcsz);
                                            int a2 = zc_alloc_temp(c);
                                            ir_emit_add(c, a2, result_temp, o8);
                                            ir_emit_deref(c, ch_val, a2);
                                        }
                                    }
                                    ir_emit_store(c, ch_val, BE(c)->fp_reg, -(sym->stack_offset - i * vcsz));
                                }
                            }
                        } else {
                            /* Integer or small struct assignment: use IR store */
                            bool rhs_is_struct_addr = (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) &&
                                                      ast_expr_is_struct_addr(c, arena, node->left);
                            if (rhs_is_struct_addr) {
                                if (zc_target_is_32bit(c) && sym->type.size > 4) zc_copy_object_words32(c, result_temp, sym->stack_offset, sym->type.size);
                                else if (sym->type.size <= 8) {
                                    int val_temp = zc_alloc_temp(c);
                                    if (sym->type.size == 1) ir_emit_load_byte(c, val_temp, result_temp);
                                    else if (sym->type.size == 2) ir_emit_load_16(c, val_temp, result_temp);
                                    else if (sym->type.size == 4) ir_emit_load_32(c, val_temp, result_temp);
                                    else ir_emit_deref(c, val_temp, result_temp);
                                    ir_emit_store(c, val_temp, BE(c)->fp_reg, -sym->stack_offset);
                                } else {
                                    int val1 = zc_alloc_temp(c);
                                    ir_emit_deref(c, val1, result_temp);
                                    ir_emit_store(c, val1, BE(c)->fp_reg, -sym->stack_offset);

                                    int off8 = zc_alloc_temp(c);
                                    ir_emit_mov_imm(c, off8, 8);
                                    int addr2 = zc_alloc_temp(c);
                                    ir_emit_add(c, addr2, result_temp, off8);

                                    int val2 = zc_alloc_temp(c);
                                    size_t rem = sym->type.size - 8;
                                    if (rem == 8) {
                                        ir_emit_deref(c, val2, addr2);
                                        ir_emit_store(c, val2, BE(c)->fp_reg, -(sym->stack_offset - 8));
                                    } else {
                                        if (rem == 1) ir_emit_load_byte(c, val2, addr2);
                                        else if (rem == 2) ir_emit_load_16(c, val2, addr2);
                                        else if (rem == 4) ir_emit_load_32(c, val2, addr2);
                                        else ir_emit_deref(c, val2, addr2);
                                        int dst_a = zc_alloc_temp(c);
                                        ir_emit_lea(c, dst_a, TEMP_NONE, -(sym->stack_offset - 8));
                                        zc_store_low_bytes(c, val2, dst_a, rem);
                                    }
                                }
                            } else {
                                ZeroCCASTNode *lnode = zero_cc_ast_get(arena, node->left);
                                ZeroCCSym *src_sym = (lnode && lnode->tag == NODE_IDENT) ? zero_cc_find_local(c, lnode->s.str) : NULL;
                                /* Sprint 450: compound-literal source lives
                                 * in its own slot; copy from there on
                                 * 32-bit targets (value temp = one word). */
                                if (!src_sym && lnode && lnode->tag == NODE_COMPOUND_LIT)
                                    src_sym = lowering_local_sym(c, lnode, lnode->s.str);
                                if (sym->type.tag == TYPE_INT128 || sym->type.tag == TYPE_UINT128) {
                                    /* GNU __int128 (Sprint 109): store the full 16 bytes.
                                     * Widen a non-128-bit initializer (e.g. a literal)
                                     * first. The extension kind follows the SOURCE
                                     * expression's signedness (C 6.3.1.3): an unsigned
                                     * 64-bit source zero-extends into a SIGNED __int128
                                     * target - keying off the target's signedness
                                     * sign-extended `__int128 x = <unsigned long with
                                     * top bit set>` with a garbage all-ones high half
                                     * (fuzz seed 20261137). */
                                    int src_u = 0;
                                    zero_cc_expr_int_info(c, arena, node->left, &src_u);
                                    int addr128 = zc_alloc_temp(c);
                                    ir_emit_lea(c, addr128, BE(c)->fp_reg, -sym->stack_offset);
                                    if (result_is_float) { result_temp = zc_emit_fp_to_i128(c, result_temp, sym->type.tag == TYPE_UINT128); result_is128 = 1; }
                                    if (zc_target_is_32bit(c)) {
                                        int slot = result_is128 ? result_temp
                                            : zc_w32_i128_from_scalar(c, result_temp, result_is64 != 0, src_u != 0);
                                        zc_w32_i128_copy(c, addr128, slot);
                                    } else {
                                        if (!result_is128) {
                                            int d = zc_alloc_temp(c);
                                            if (src_u) ir_emit_zext64_128(c, d, result_temp);
                                            else ir_emit_sext64_128(c, d, result_temp);
                                            result_temp = d;
                                        }
                                        ir_emit_store128(c, result_temp, addr128);
                                    }
                                    c->expr.is_float = 0;
                                    return;
                                }
                                if (src_sym && (src_sym->type.tag == TYPE_STRUCT || src_sym->type.tag == TYPE_UNION) && sym->type.size > 16) {
                                    int num_chunks = (int)((sym->type.size + 7) / 8);
                                    for (int ch = 0; ch < num_chunks; ch++) {
                                        int ch_val = zc_alloc_temp(c);
                                        zc_sym_load(c, src_sym, ch * 8, ch_val); /* Sprint 780 */
                                        ir_emit_store(c, ch_val, BE(c)->fp_reg, -(sym->stack_offset - ch * 8));
                                    }
                                } else if (zc_target_is_32bit(c) && src_sym && !src_sym->is_promoted && !sym->is_promoted &&
                                           (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) &&
                                           (src_sym->type.tag == TYPE_STRUCT || src_sym->type.tag == TYPE_UNION) &&
                                           sym->type.size > 4) {
                                    /* Sprint 441: 5-8B struct copy on 32-bit: a value temp holds
                                     * one word, so copy both words from the source slot. */
                                    int sa = zc_sym_addr(c, src_sym, 0); /* Sprint 780 */
                                    zc_copy_object_words32(c, sa, sym->stack_offset, sym->type.size);
                                } else {
                                    ir_emit_store(c, lower_local_init_value(c, result_temp, &sym->type, result_is128), BE(c)->fp_reg, -sym->stack_offset);
                                    if (zc_target_is_32bit(c) && (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) && sym->type.size > 4 && sym->type.size <= 8) {
                                        /* RV32 ILP32 / AAPCS32 ABI: second 4-byte chunk returned in a1/r1 (VREG_2) */
                                        ir_emit_store(c, VREG_2, BE(c)->fp_reg, -(sym->stack_offset - 4));
                                    } else if ((sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) && sym->type.size > 8 && sym->type.size <= 16) {
                                        /* System V AMD64 ABI: second eightbyte returned in rdx (VREG_2)
                                         * Canonical secondary value register: VREG_2 maps to rdx/x1/a1
                                         * via regalloc_get_reg_for_temp. Store only the remaining
                                         * (size-8) bytes - a full 8-byte store scribbles the bytes
                                         * adjacent to the slot (c-torture execute/va-arg-22). */
                                        int dst_addr = zc_alloc_temp(c);
                                        ir_emit_lea(c, dst_addr, TEMP_NONE, -(sym->stack_offset - 8));
                                        zc_store_low_bytes(c, VREG_2, dst_addr, sym->type.size - 8);
                                    }
                                }
                            }
                        }
                    }
                }
            }
            c->expr.is_float = 0;
        }
    }
}

void lower_stmt_static_assert(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
    if (node && node->left != AST_NULL) lower_expr(c, arena, node->left);
}

void lower_stmt_return(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
    /* If currently expanding an inlined function call, redirect return to the target temp and jump to exit label */
    if (c->lowering.inlining.active_depth > 0) {
        if (node && node->left != AST_NULL) {
            ZcExprVal rv = lower_expr_val(c, arena, node->left);
            int res = rv.temp;
            const ZeroCCType *inl_dst = &c->lowering.inlining.return_type;
            if (res != TEMP_NONE && !inl_dst->is_complex &&
                zc_ext80_exp_type(c, zc_ext80_exp_typeof(c, arena, node->left))) {
                res = zc_ext80_exp_to_zt(c, res, inl_dst);
                rv.is_float = c->expr.is_float;
                rv.is_128 = c->expr.is_128;
            }
            if (res != TEMP_NONE &&
                !zero_cc_type_is_complex(inl_dst)) {
                ZeroCCASTNode *recx = zero_cc_ast_get(arena, node->left);
                TypeInfo *recx_ti = recx ? ast_node_get_typeinfo(c, recx) : NULL;
                if (recx_ti && recx_ti->kind == TYPE_KIND_COMPLEX) {
                    res = zc_complex_to_scalar(c, res, recx_ti,
                        c->lowering.inlining.return_type.tag == TYPE_FLOAT ||
                        c->lowering.inlining.return_type.tag == TYPE_DOUBLE ||
                        c->lowering.inlining.return_type.is_long_double,
                        c->lowering.inlining.return_type.tag == TYPE_BOOL,
                        c->lowering.inlining.return_type.size,
                        zero_cc_type_is_unsigned(&c->lowering.inlining.return_type));
                    rv.is_float = c->expr.is_float != 0;
                }
            }
            if (zc_f128_active(c) && res != TEMP_NONE &&
                !zc_zt_is_quad(c, &c->lowering.inlining.return_type)) {
                /* Quad source, non-quad inlined return type: convert
                 * before the half/bf16/int handling below (which would
                 * read the object's address as the value). */
                ZeroCCASTNode *req = zero_cc_ast_get(arena, node->left);
                TypeInfo *req_ti = req ? ast_node_get_typeinfo(c, req) : NULL;
                if (zc_ti_is_quad(c, req_ti)) {
                    res = zc_f128_convert_from_zt(c, res, &c->lowering.inlining.return_type);
                    c->expr.half_value_temp = TEMP_NONE;
                }
            }
            if (zc_dec_active(c) && res != TEMP_NONE) {
                /* Decimal inlined return: convert to the return width
                 * (or out of decimal) before the generic move below. */
                ZeroCCASTNode *red = zero_cc_ast_get(arena, node->left);
                TypeInfo *red_ti = red ? ast_node_get_typeinfo(c, red) : NULL;
                int rw = zc_dec_width_zt(&c->lowering.inlining.return_type);
                int sw = zc_dec_width_ti(red_ti);
                if (rw) {
                    if (sw != rw) res = zc_dec_from_value(c, res, red_ti, rw);
                    c->expr.half_value_temp = TEMP_NONE;
                } else if (sw) {
                    res = zc_dec_to_value_zt(c, res, sw, &c->lowering.inlining.return_type);
                    c->expr.half_value_temp = TEMP_NONE;
                }
            }
            if (c->lowering.inlining.return_type.is_half && c->lowering.inlining.return_type.size == 2 && res != TEMP_NONE) {
                if (rv.is_float && rv.half_value_temp == res &&
                    rv.half_bits_temp != TEMP_NONE) {
                    /* Just-widened half: reuse the bits (see the
                     * non-inlined return path). */
                    res = rv.half_bits_temp;
                } else {
                    if (!c->expr.is_float) {
                        int hf = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)hf, (uint32_t)res);
                        res = hf;
                    }
                    int hb = zc_alloc_temp(c);
                    zc_emit_cvtd2h(c, (uint32_t)hb, (uint32_t)res);
                    res = hb;
                }
                c->expr.is_float = 0;
            }
            if (c->lowering.inlining.return_type.is_bf16 && c->lowering.inlining.return_type.size == 2 && res != TEMP_NONE) {
                if (rv.is_float && rv.half_value_temp == res &&
                    rv.half_bits_temp != TEMP_NONE) {
                    res = rv.half_bits_temp;
                } else {
                    if (!c->expr.is_float) {
                        int hf = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)hf, (uint32_t)res);
                        res = hf;
                    }
                    int hb = zc_alloc_temp(c);
                    zc_emit_cvtd2bf(c, (uint32_t)hb, (uint32_t)res);
                    res = hb;
                }
                c->expr.is_float = 0;
            }
            res = zc_inline_ret_to_fp(c, arena, node->left, res);
            if (res != TEMP_NONE && !c->lowering.inlining.return_is_variadic && c->lowering.inlining.return_type.size <= 4 &&
                zc_a32_hfa_return(c, &c->lowering.inlining.return_type, NULL, NULL) && !ast_expr_is_struct_addr(c, arena, node->left)) {
                /* Sprint 830: inlined HFA result is address-form for the
                 * caller; a single-word value spills to a slot. */
                res = zc_spill_word_addr(c, res);
                c->expr.is_float = 0;
            }
            if (c->lowering.inlining.return_type.tag != TYPE_VOID) {
                /* Sprint 110: 128-bit return. Mirror the non-inlined path
                 * (below): widen a narrow expression to GPR128 per the
                 * return type's signedness, and copy the FULL 16-byte value
                 * into the target temp (OP_MOV_REG moves one 64-bit half).
                 * Without the widen, `return 5;` in an inlined
                 * `__int128 f()` leaves a 64-bit temp that the caller
                 * misclassifies as GPR128 (garbage high half). */
                bool ret128 = (c->lowering.inlining.return_type.tag == TYPE_INT128 || c->lowering.inlining.return_type.tag == TYPE_UINT128);
                bool ret64 = (zc_target_is_32bit(c) && (c->lowering.inlining.return_type.tag == TYPE_INT64 || c->lowering.inlining.return_type.tag == TYPE_UINT64));
                /* Quad model: a __float128 return value is the ADDRESS
                 * of its 16-byte object (res already holds it); it moves
                 * with a plain integer move, never an FMOV, and takes no
                 * int extension. */
                bool retf128 = zc_zt_is_quad(c, &c->lowering.inlining.return_type);
                /* Decimal returns: _Decimal64 moves by FMOV (raw bits
                 * in an FP temp); _Decimal32 (GPR bits) and _Decimal128
                 * (object address) move by integer move and take no
                 * int extension. */
                bool retdec = (c->lowering.inlining.return_type.is_decimal && zc_dec_active(c));
                bool retdec_bits = retdec && zc_dec_width_zt(&c->lowering.inlining.return_type) != 64;
                if (!c->expr.is_float) {
                    if (retf128 || retdec) {
                        /* address-form: nothing to widen */
                    } else if (ret128) {
                        if (!c->expr.is_128) {
                            /* Extension kind follows the RETURNED expression's
                             * signedness, not the return type's (C 6.3.1.3 -
                             * `__int128 f(void){ unsigned long u = -1; return u; }`
                             * must zero-extend). */
                            int src_u = 0;
                            zero_cc_expr_int_info(c, arena, node->left, &src_u);
                            if (zc_target_is_32bit(c)) { res = zc_w32_i128_from_scalar(c, res, c->expr.is_64 != 0, src_u != 0); c->expr.is_64 = 0; }
                            else { int d = zc_alloc_temp(c); if (src_u) ir_emit_zext64_128(c, d, res); else ir_emit_sext64_128(c, d, res); res = d; }
                        }
                    } else if (ret64) {
                        if (!c->expr.is_64) { int d = zc_alloc_temp(c);
                            if (zero_cc_type_is_unsigned(&c->lowering.inlining.return_type)) ir_emit_zext32_64(c, d, res); else ir_emit_sext32_64(c, d, res);
                            res = d; }
                    } else {
                        zero_cc_emit_int_extend(c, res, &c->lowering.inlining.return_type);
                    }
                } else if (ret128) res = zc_emit_fp_to_i128(c, res, c->lowering.inlining.return_type.tag == TYPE_UINT128);
                if (c->lowering.inlining.return_target_temp >= 0 && res >= 0 && res != c->lowering.inlining.return_target_temp) {
                    if (ret128 && zc_target_is_32bit(c))
                        ir_emit_mov_reg(c, c->lowering.inlining.return_target_temp, res);
                    else if (ret128) ir_emit_mov128(c, c->lowering.inlining.return_target_temp, res);
                    else if (ret64) ir_emit_mov64(c, c->lowering.inlining.return_target_temp, res);
                    else if (!retf128 && !retdec_bits && (c->expr.is_float ||
                             c->lowering.inlining.return_type.tag == TYPE_FLOAT ||
                             c->lowering.inlining.return_type.tag == TYPE_DOUBLE))
                        ir_emit_fmov(c, (uint32_t)c->lowering.inlining.return_target_temp, (uint32_t)res);
                    else ir_emit_mov_reg(c, c->lowering.inlining.return_target_temp, res);
                }
            }
        }
        /* A void return (a bare `return;`, or a valueless exit from a void
         * body) reaches the exit label without defining
         * `return_target_temp` - the fallthrough materialization after the
         * cloned body is jumped over.  The caller may still read the call
         * expression's "value" (a ternary arm MOVs it into its result temp),
         * so materialize VREG_0 exactly like the non-inlined path does after
         * the CALL (c-torture compile/pr39394: `x ? f1() : f1()` with inline
         * void bodies). */
        if (c->lowering.inlining.return_type.tag == TYPE_VOID &&
            c->lowering.inlining.return_target_temp >= 0) {
            ir_emit_mov_reg(c, c->lowering.inlining.return_target_temp, VREG_0);
        }
        if (c->lowering.inlining.return_target_label != 0) {
            ir_emit_jmp(c, c->lowering.inlining.return_target_label);
        }
        return;
    }

    if (node && node->left != AST_NULL) {
        ZeroCCFunction *ext_fn = zero_cc_get_current_fn(c);
        if (zc_ext80_return_abi(c, arena, node->left, ext_fn) ||
            zc_ext80_return_small_struct(c, arena, node->left, ext_fn) ||
            zc_return_f32_pair(c, arena, node->left, ext_fn)) return;
        if (ext_fn && !ext_fn->is_variadic &&
            (zc_a32_abi_vec128(c, &ext_fn->return_type) || zc_a64_abi_vec8(c, &ext_fn->return_type))) {
            int addr = lower_expr(c, arena, node->left);
            if (c->tgt.isa == ISA_AARCH32) zc_a32_hfa_load_lanes(c, 8, 2, addr);
            else ir_emit_vloadsd(c, VREG_F0, (uint32_t)addr);
            c->expr.is_float = 0;
            ir_emit_jmp(c, c->lowering.epilogue_label);
            return;
        }
        ZeroCCASTNode *ret_expr = zero_cc_ast_get(arena, node->left);
        if (ret_expr && ret_expr->tag == NODE_CALL) {
            if (zc_try_lower_tail_call(c, arena, node->left, ret_expr)) {
                return;
            }
        }
        ZeroCCSym *sym = (ret_expr && ret_expr->tag == NODE_IDENT) ? zero_cc_find_local(c, ret_expr->s.str) : NULL;
        ZeroCCFunction *cur_fn2 = zero_cc_get_current_fn(c);
        if (cur_fn2 && cur_fn2->return_type.tag == TYPE_VOID) {
            (void)lower_expr(c, arena, node->left);
            c->expr.is_float = 0;
            ir_emit_jmp(c, c->lowering.epilogue_label);
            return;
        }
        if (cur_fn2 && cur_fn2->return_type.is_half && cur_fn2->return_type.size == 2) {
            /* _Float16 return: the binary16 bits travel in VREG_0 (rax)
             * on the internal convention, or in the low 16 bits of
             * xmm0 (VREG_F0) under the x86-64 System V gcc ABI. */
            ZcExprVal rv = lower_expr_val(c, arena, node->left);
            int res = rv.temp;
            if (res != TEMP_NONE) {
                int hb = TEMP_NONE;
                if (rv.is_float && rv.half_value_temp == res &&
                    rv.half_bits_temp != TEMP_NONE) {
                    /* The value is a just-widened half (object load or
                     * call result): narrowing it back is the identity,
                     * so reuse the recorded bits instead of calling the
                     * cvtd2h helper - which is what makes the helper's
                     * own definition in zero_rt recurse. */
                    hb = rv.half_bits_temp;
                }
                if (hb == TEMP_NONE) {
                    if (!c->expr.is_float) {
                        int hf = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)hf, (uint32_t)res);
                        res = hf;
                    }
                    hb = zc_alloc_temp(c);
                    zc_emit_cvtd2h(c, (uint32_t)hb, (uint32_t)res);
                }
                if (zc_half_fp_abi(c, &cur_fn2->return_type) &&
                    !cur_fn2->is_ms_abi && !cur_fn2->is_nested &&
                    !(c->tgt.isa == ISA_AARCH32 && cur_fn2->is_variadic)) {
                    /* No GPR->XMM move in the IR: round-trip the bits
                     * through a frame slot into xmm0 (the same trick
                     * as the _Complex float return). */
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    int32_t hb_off = c->loc.stack_frame;
                    ir_emit_store(c, hb, BE(c)->fp_reg, -hb_off);
                    int haddr = zc_alloc_temp(c);
                    ir_emit_lea(c, haddr, BE(c)->fp_reg, -hb_off);
                    ir_emit_vloadsd(c, (uint32_t)VREG_F0, (uint32_t)haddr);
                } else {
                    ir_emit_mov_reg(c, VREG_0, hb);
                }
            }
            c->expr.is_float = 0;
            ir_emit_jmp(c, c->lowering.epilogue_label);
            return;
        }
        if (cur_fn2 && cur_fn2->return_type.is_bf16 && cur_fn2->return_type.size == 2) {
            /* __bf16 return: same travel as _Float16 (bits in rax on the
             * internal convention, low 16 bits of xmm0 under the FP ABI). */
            ZcExprVal rv = lower_expr_val(c, arena, node->left);
            int res = rv.temp;
            if (res != TEMP_NONE) {
                int hb = TEMP_NONE;
                if (rv.is_float && rv.half_value_temp == res &&
                    rv.half_bits_temp != TEMP_NONE) {
                    /* Just-widened bf16: narrowing back is the identity
                     * (also keeps __truncdfbf2's own definition from
                     * recursing through this path). */
                    hb = rv.half_bits_temp;
                }
                if (hb == TEMP_NONE) {
                    if (!c->expr.is_float) {
                        int hf = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)hf, (uint32_t)res);
                        res = hf;
                    }
                    hb = zc_alloc_temp(c);
                    zc_emit_cvtd2bf(c, (uint32_t)hb, (uint32_t)res);
                }
                if (zc_bf16_fp_abi(c, &cur_fn2->return_type) &&
                    !cur_fn2->is_ms_abi && !cur_fn2->is_nested &&
                    !(c->tgt.isa == ISA_AARCH32 && cur_fn2->is_variadic)) {
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    int32_t hb_off = c->loc.stack_frame;
                    ir_emit_store(c, hb, BE(c)->fp_reg, -hb_off);
                    int haddr = zc_alloc_temp(c);
                    ir_emit_lea(c, haddr, BE(c)->fp_reg, -hb_off);
                    ir_emit_vloadsd(c, (uint32_t)VREG_F0, (uint32_t)haddr);
                } else {
                    ir_emit_mov_reg(c, VREG_0, hb);
                }
            }
            c->expr.is_float = 0;
            ir_emit_jmp(c, c->lowering.epilogue_label);
            return;
        }
        /* GNU 128-bit return: (VREG_0, VREG_2) = (rax, rdx) pair, low then high (SysV AMD64). */
        if (cur_fn2 && (cur_fn2->return_type.tag == TYPE_INT128 ||
                        cur_fn2->return_type.tag == TYPE_UINT128)) {
            int res = lower_expr(c, arena, node->left);
            if (zc_target_is_32bit(c)) { /* Sprint 765: sret copy into the caller's buffer. */
                if (!c->expr.is_128) { int src_u = 0; zero_cc_expr_int_info(c, arena, node->left, &src_u);
                    res = c->expr.is_float ? zc_emit_fp_to_i128(c, res, cur_fn2->return_type.tag == TYPE_UINT128)
                        : zc_w32_i128_from_scalar(c, res, c->expr.is_64 != 0, src_u != 0); c->expr.is_64 = 0; }
                int dst = zc_alloc_temp(c); ir_emit_load(c, dst, BE(c)->fp_reg, -cur_fn2->sret_stack_offset);
                zc_emit_mem_copy(c, res, dst, 16); ir_emit_load(c, VREG_0, BE(c)->fp_reg, -cur_fn2->sret_stack_offset);
                c->expr.is_float = 0; c->expr.is_128 = 0; ir_emit_jmp(c, c->lowering.epilogue_label); return;
            }
            if (!c->expr.is_128) {
                /* Extension follows the returned expression's signedness (C 6.3.1.3), not the return type's. */
                int src_u = 0;
                zero_cc_expr_int_info(c, arena, node->left, &src_u);
                if (c->expr.is_float) res = zc_emit_fp_to_i128(c, res, cur_fn2->return_type.tag == TYPE_UINT128);
                else { int d = zc_alloc_temp(c); if (src_u) ir_emit_zext64_128(c, d, res); else ir_emit_sext64_128(c, d, res); res = d; }
            }
            ir_emit_mov_reg(c, VREG_0, res);   /* lo -> rax */
            ir_emit_hi128(c, VREG_2, res);     /* hi -> rdx */
            c->expr.is_float = 0;
            c->expr.is_128 = 0;
            ir_emit_jmp(c, c->lowering.epilogue_label);
            return;
        }
        if (cur_fn2 && zc_ilp32_i64_ret_pair(c, &cur_fn2->return_type)) {
            int res = lower_expr(c, arena, node->left);
            if (!c->expr.is_64) {
                int d = zc_alloc_temp(c);
                if (zero_cc_type_is_unsigned(&cur_fn2->return_type)) ir_emit_zext32_64(c, d, res);
                else ir_emit_sext32_64(c, d, res);
                res = d;
            }
            int lo = zc_alloc_temp(c);
            int hi = zc_alloc_temp(c);
            ir_emit_trunc64_32(c, lo, res);
            ir_emit_hi64(c, hi, res);
            ir_emit_mov_reg(c, VREG_0, lo);   /* lo -> a0 (VREG_0) */
            ir_emit_mov_reg(c, VREG_2, hi);   /* hi -> a1 (VREG_2 on riscv) */
            c->expr.is_float = 0;
            c->expr.is_64 = 0;
            ir_emit_jmp(c, c->lowering.epilogue_label);
            return;
        }
        bool ret_cx_type = (cur_fn2 && zero_cc_type_is_complex(&cur_fn2->return_type));
        if (ret_cx_type) {
            bool ret_cx_is_fp = (cur_fn2->return_type.base &&
                                 (cur_fn2->return_type.base->tag == TYPE_FLOAT ||
                                  cur_fn2->return_type.base->tag == TYPE_DOUBLE ||
                                  cur_fn2->return_type.base->is_long_double));
            size_t ret_esz = (cur_fn2->return_type.base && cur_fn2->return_type.base->size > 0)
                             ? cur_fn2->return_type.base->size : (ret_cx_is_fp ? 8 : 4);
            size_t ret_csz = cur_fn2->return_type.size ? cur_fn2->return_type.size : ret_esz * 2;
            /* Sprint 834: AArch32 _Complex float returns in s0/s1;
             * a variadic AArch32 floating _Complex return is sret. */
            bool a32_cf = c->tgt.isa == ISA_AARCH32 && ret_cx_is_fp && ret_esz == 4;
            bool a32_cx_sret = c->tgt.isa == ISA_AARCH32 && ret_cx_is_fp &&
                               ret_esz <= 8 && cur_fn2->is_variadic;
            bool scalar_cx_object = c->tgt.isa != ISA_X86_64 && ret_cx_is_fp &&
                                    (ret_esz == 4 || ret_esz == 8);

            int caddr = TEMP_NONE;
            TypeInfo *r_ti = ast_node_get_typeinfo(c, ret_expr);
            const TypeInfo *src_elem = r_ti && r_ti->kind == TYPE_KIND_COMPLEX
                                       ? r_ti->details.array.base : NULL;
            if (sym && zero_cc_type_is_complex(&sym->type)) {
                caddr = zc_sym_addr(c, sym, 0);
            } else {
                int cval = lower_expr(c, arena, node->left);
                bool rhs_is_cx = (r_ti && r_ti->kind == TYPE_KIND_COMPLEX);
                if (!rhs_is_cx && ret_expr && ret_expr->tag == NODE_IDENT) {
                    ZeroCCGlobalVar *gv = find_global_var(c, ret_expr->s.str);
                    if (gv && zero_cc_type_is_complex(&gv->type)) rhs_is_cx = true;
                }
                if (!rhs_is_cx && scalar_cx_object) {
                    int model = c->expr.is_float ? cval : zc_emit_int_to_fp(c, cval, r_ti, ret_esz == 4);
                    caddr = zc_cx_scalar_return_object(c, model, (unsigned)ret_esz);
                } else if (c->expr.is_float) {
                    /* Scalar float operand */
                    if (ret_cx_is_fp) {
                        /* Sprint 115m: float-complex return narrows the
                         * model double into the low 32 bits of xmm0 (the
                         * ABI float pattern) instead of a raw fmov. */
                        if (ret_esz == 4)
                            ir_emit_cvttsd2ss(c, (uint32_t)VREG_F0, (uint32_t)cval);
                        else
                            ir_emit_fmov(c, (uint32_t)VREG_F0, (uint32_t)cval);
                        int rz = zc_alloc_temp(c);
                        ir_emit_fmov_imm(c, (uint32_t)rz, (int64_t)zc_rodata_double_offset(c, 0.0));
                        ir_emit_fmov(c, (uint32_t)VREG_F1, (uint32_t)rz);
                        if (ret_esz == 16 && c->tgt.isa == ISA_X86_64 && !c->is_win64_abi &&
                            !(cur_fn2 && cur_fn2->is_ms_abi)) { /* 526: ST0:ST1 */
                            zc_x87_complex_ld_return(c, cval, rz);
                        }
                    } else {
                        int ival = zc_alloc_temp(c);
                        ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = ival,
                                           .temp_src1 = cval, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                        ir_emit_mov_reg(c, VREG_0, ival);
                        if (ret_csz > 8) ir_emit_mov_imm(c, VREG_2, 0);
                    }
                    c->expr.is_float = 0;
                    ir_emit_jmp(c, c->lowering.epilogue_label);
                    return;
                } else if (!rhs_is_cx) {
                    /* Scalar integer operand */
                    if (ret_cx_is_fp) {
                        int fv = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)fv, (uint32_t)cval);
                        if (ret_esz == 4)
                            ir_emit_cvttsd2ss(c, (uint32_t)VREG_F0, (uint32_t)fv);
                        else
                            ir_emit_fmov(c, (uint32_t)VREG_F0, (uint32_t)fv);
                        int rz = zc_alloc_temp(c);
                        ir_emit_fmov_imm(c, (uint32_t)rz, (int64_t)zc_rodata_double_offset(c, 0.0));
                        ir_emit_fmov(c, (uint32_t)VREG_F1, (uint32_t)rz);
                        if (ret_esz == 16 && c->tgt.isa == ISA_X86_64 && !c->is_win64_abi &&
                            !(cur_fn2 && cur_fn2->is_ms_abi)) { /* 526: ST0:ST1 */
                            zc_x87_complex_ld_return(c, fv, rz);
                        }
                    } else {
                        ir_emit_mov_reg(c, VREG_0, cval);
                        if (ret_csz > 8) ir_emit_mov_imm(c, VREG_2, 0);
                    }
                    c->expr.is_float = 0;
                    ir_emit_jmp(c, c->lowering.epilogue_label);
                    return;
                }
                if (caddr == TEMP_NONE) caddr = cval;
            }

            /* Convert the components before the ABI loads. A narrower source
             * places its imaginary component at its own element width, not
             * at the destination width. */
            size_t src_esz = type_size(src_elem);
            if (!zc_target_is_32bit(c) && src_elem && src_esz != ret_esz &&
                (src_esz == 1 || src_esz == 2 || src_esz == 4 || src_esz == 8 || src_esz == 16)) {
                c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                c->loc.stack_frame += 32;
                int dst = zc_alloc_temp(c);
                ir_emit_lea(c, dst, BE(c)->fp_reg, -c->loc.stack_frame);
                for (int part = 0; part < 2; ++part) {
                    int sa = caddr, da = dst;
                    if (part) {
                        int so = zc_alloc_temp(c), doff = zc_alloc_temp(c);
                        sa = zc_alloc_temp(c); da = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, so, (int)src_esz);
                        ir_emit_add(c, sa, caddr, so);
                        ir_emit_mov_imm(c, doff, (int)ret_esz);
                        ir_emit_add(c, da, dst, doff);
                    }
                    int word = zc_alloc_temp(c);
                    if (type_is_floating(src_elem) && ret_cx_is_fp) {
                        if (src_esz == 4) ir_emit_vloadss(c, word, (uint32_t)sa); else ir_emit_vloadsd(c, word, (uint32_t)sa);
                        if (ret_esz == 4) ir_emit_vstoress(c, (uint32_t)da, (uint32_t)word); else ir_emit_vstoresd(c, (uint32_t)da, (uint32_t)word); continue;
                    }
                    if (src_esz == 1) ir_emit_load_byte(c, word, sa);
                    else if (src_esz == 2) ir_emit_load_16(c, word, sa);
                    else if (src_esz == 4) ir_emit_load_32(c, word, sa);
                    else ir_emit_deref(c, word, sa);
                    lower_extend_narrow(c, word, src_elem);
                    if (ret_esz == 1) ir_emit_store_byte(c, word, da);
                    else if (ret_esz == 2) ir_emit_store_16(c, word, da);
                    else if (ret_esz == 4) ir_emit_store_32(c, word, da);
                    else ir_emit_store_64(c, word, da);
                }
                caddr = dst;
            }
            if (a32_cx_sret) {
                int dst = zc_alloc_temp(c);
                ir_emit_load(c, dst, BE(c)->fp_reg, -cur_fn2->sret_stack_offset);
                zc_emit_mem_copy(c, caddr, dst, (int)ret_csz);
                ir_emit_load(c, VREG_0, BE(c)->fp_reg, -cur_fn2->sret_stack_offset);
                c->expr.is_float = 0;
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            }
            if (ret_cx_is_fp) {
                int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)ret_esz);
                int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, caddr, o2);
                if (ret_esz == 4 && zc_cfloat_return_packed(c)) {
                    /* psABI: a _Complex float return is ONE register - real
                     * in the low 32 bits, imaginary in the HIGH 32 bits.
                     * The stack object already holds that exact 8-byte bit
                     * pattern ({real @+0, imag @+4}), so one raw 8-byte
                     * load (vloadsd = movsd/ldr d/fld) builds the register;
                     * gcc does the same memory round-trip. */
                    ir_emit_vloadsd(c, (uint32_t)VREG_F0, (uint32_t)caddr);
                } else if (a32_cf) {
                    /* Sprint 834: s0/s1 are lanes 0/1 of d0. */
                    ir_emit_vloadss_raw_lane(c, (uint32_t)VREG_F0, (uint32_t)caddr, 0);
                    ir_emit_vloadss_raw_lane(c, (uint32_t)VREG_F0, (uint32_t)a2, 1);
                } else if (ret_esz == 4) {
                    /* AArch64 and RISC-V: two separate float registers. */
                    ir_emit_vloadss_raw(c, (uint32_t)VREG_F0, (uint32_t)caddr);
                    ir_emit_vloadss_raw(c, (uint32_t)VREG_F1, (uint32_t)a2);
                } else if (ret_esz == 16 && c->tgt.isa == ISA_X86_64 && !c->is_win64_abi &&
                           !(cur_fn2 && cur_fn2->is_ms_abi)) {
                    /* Sprint 526: _Complex long double returns in ST0:ST1. */
                    int rv = zc_alloc_temp(c), iv = zc_alloc_temp(c);
                    ir_emit_vloadsd(c, (uint32_t)rv, (uint32_t)caddr);
                    ir_emit_vloadsd(c, (uint32_t)iv, (uint32_t)a2);
                    zc_x87_complex_ld_return(c, rv, iv);
                } else {
                    ir_emit_vloadsd(c, (uint32_t)VREG_F0, (uint32_t)caddr);
                    ir_emit_vloadsd(c, (uint32_t)VREG_F1, (uint32_t)a2);
                }
            } else {
                if (ret_csz <= 8 && !(ret_csz == 8 && zc_target_is_32bit(c))) {
                    if (ret_csz == 1 || ret_csz == 2) ir_emit_load_16(c, VREG_0, caddr);
                    else if (ret_csz == 4) ir_emit_load_32(c, VREG_0, caddr);
                    else ir_emit_deref(c, VREG_0, caddr);
                } else {
                    /* Sprint 425: 8-byte integer complex on 32-bit returns both
                     * 4-byte halves in the register pair (second word at +4). */
                    /* Both halves are loaded into temps first: loading VREG_0 and
                     * then computing the second address let the allocator hand
                     * that temp the register VREG_0 already held (riscv64
                     * returned the stack address as the real part). */
                    int w0 = zc_alloc_temp(c);
                    ir_emit_deref(c, w0, caddr);
                    int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, ret_csz > 8 ? 8 : 4);
                    int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, caddr, o2);
                    int w1 = zc_alloc_temp(c);
                    ir_emit_deref(c, w1, a2);
                    ir_emit_mov_reg(c, VREG_0, w0);
                    ir_emit_mov_reg(c, VREG_2, w1);
                }
            }
            c->expr.is_float = 0;
            ir_emit_jmp(c, c->lowering.epilogue_label);
            return;
        }

        {
            /* C99 6.8.6.4: complex value returned from a scalar function:
             * convert the address-form object (was ident-only, so
             * `return vr + vi*I;` returned the object's address). */
            TypeInfo *ret_ti_cx = ret_expr ? ast_node_get_typeinfo(c, ret_expr) : NULL;
            if (cur_fn2 && ret_ti_cx && ret_ti_cx->kind == TYPE_KIND_COMPLEX &&
                !zero_cc_type_is_complex(&cur_fn2->return_type)) {
                int caddr = lower_expr(c, arena, node->left);
                bool ret_fp = cur_fn2->return_type.tag == TYPE_FLOAT ||
                              cur_fn2->return_type.tag == TYPE_DOUBLE ||
                              cur_fn2->return_type.is_long_double;
                int conv = zc_complex_to_scalar(c, caddr, ret_ti_cx, ret_fp,
                    cur_fn2->return_type.tag == TYPE_BOOL, cur_fn2->return_type.size,
                    zero_cc_type_is_unsigned(&cur_fn2->return_type));
                if (ret_fp) {
                    if (cur_fn2->return_type.tag == TYPE_FLOAT)
                        ir_emit_cvtsd2ss(c, (uint32_t)VREG_F0, (uint32_t)conv);
                    else
                        ir_emit_fmov(c, (uint32_t)VREG_F0, (uint32_t)conv);
                    c->expr.is_float = 1;
                } else {
                    ir_emit_mov_reg(c, VREG_0, conv);
                    c->expr.is_float = 0;
                }
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            }
        }

        if (sym && (zero_cc_type_is_struct_or_union(&sym->type) || zero_cc_type_is_vector(&sym->type))) {
            if (sym->is_capture_mirror) {
                /* Sprint 579: returning a captured aggregate copies
                 * from the enclosing object (mirror pointer), not the
                 * frame slot holding that pointer. */
                int src = zc_sym_addr(c, sym, 0);
                bool uses_sret_m = cur_fn2 && zero_cc_abi_type_uses_sret(c, &cur_fn2->return_type);
                if (!uses_sret_m && (sym->type.size <= 16 || zc_a32_hfa_return(c, &sym->type, NULL, NULL)) && !zero_cc_type_is_vector(&sym->type)) {
                    if (cur_fn2 && !cur_fn2->is_variadic && zc_a32_hfa_return(c, &sym->type, NULL, NULL)) {
                        zc_emit_ret_regs_from(c, &sym->type, src);
                        ir_emit_jmp(c, c->lowering.epilogue_label);
                        return;
                    }
                    bool u0fp = zc_target_traits(c)->struct_units_split_fp &&
                                sym->type.size > 8 && zc_struct_unit_is_fp(&sym->type, 0);
                    bool u1fp = zc_target_traits(c)->struct_units_split_fp &&
                                sym->type.size > 8 && zc_struct_unit_is_fp(&sym->type, 1);
                    if (u0fp) ir_emit_vloadsd(c, (uint32_t)VREG_F0, (uint32_t)src);
                    else ir_emit_deref(c, VREG_0, src);
                    if (sym->type.size > 8) {
                        int src1 = zc_sym_addr(c, sym, 8);
                        if (u1fp) ir_emit_vloadsd(c, (uint32_t)(u0fp ? VREG_F1 : VREG_F0), (uint32_t)src1);
                        else if (u0fp) ir_emit_deref(c, VREG_0, src1);
                        else ir_emit_deref(c, VREG_2, src1);
                    }
                    ir_emit_jmp(c, c->lowering.epilogue_label);
                    return;
                }
                if (!uses_sret_m && zero_cc_type_is_vector(&sym->type) &&
                    sym->type.size == 16) {
                    ir_emit_vload(c, (uint32_t)VREG_F0, (uint32_t)src);
                    ir_emit_jmp(c, c->lowering.epilogue_label);
                    return;
                }
                ZeroCCFunction *cur_fn_m = zero_cc_get_current_fn(c);
                int32_t sret_off_m = cur_fn_m ? cur_fn_m->sret_stack_offset : 0;
                int dst = zc_alloc_temp(c);
                ir_emit_load(c, dst, BE(c)->fp_reg, -sret_off_m);
                zc_emit_mem_copy(c, src, dst, sym->type.size);
                ir_emit_load(c, VREG_0, BE(c)->fp_reg, -sret_off_m);
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            }
            if (sym->is_promoted) {
                if (cur_fn2 && !cur_fn2->is_variadic && zc_a32_hfa_return(c, &sym->type, NULL, NULL)) { /* spill word, load lanes */
                    zc_emit_ret_regs_from(c, &sym->type, zc_spill_word_addr(c, sym->promoted_vreg));
                    ir_emit_jmp(c, c->lowering.epilogue_label);
                    return;
                }
                ir_emit_mov_reg(c, VREG_0, sym->promoted_vreg);
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            }
            int32_t struct_offset = -sym->stack_offset;
            bool uses_sret = cur_fn2 && zero_cc_abi_type_uses_sret(c, &cur_fn2->return_type);
            /* Sprint 527: struct { long double x; } returns in ST0. */
            if (cur_fn2 && !cur_fn2->is_ms_abi && c->tgt.isa == ISA_X86_64 &&
                !c->is_win64_abi && zc_abi_struct_x87_return(&cur_fn2->return_type)) {
                c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 16;
                zc_x87_ld_to_st0(c, struct_offset, -c->loc.stack_frame);
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            }
            if (!uses_sret && cur_fn2 && !cur_fn2->is_variadic && zc_a32_hfa_return(c, &sym->type, NULL, NULL)) {
                int addr = zc_alloc_temp(c);
                ir_emit_lea(c, addr, BE(c)->fp_reg, struct_offset);
                zc_emit_ret_regs_from(c, &sym->type, addr);
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            } else if (!uses_sret && zc_target_is_32bit(c) && sym->type.size > 4 && sym->type.size <= 8) {
                /* ILP32 ABI: 5-8 byte struct returned across a0/r0 (VREG_0) and a1/r1 (VREG_2) */
                ir_emit_load(c, VREG_0, BE(c)->fp_reg, struct_offset);
                ir_emit_load(c, VREG_2, BE(c)->fp_reg, struct_offset + 4);
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            } else if (!uses_sret && sym->type.size <= 8) {
                /* System V AMD64 ABI: <=8 byte struct returned in rax (VREG_0) */
                ir_emit_load(c, VREG_0, BE(c)->fp_reg, struct_offset);
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            } else if (!uses_sret && zero_cc_abi_vec512_in_zmm_cur(c, &sym->type)) {
                /* System V AMD64 + AVX-512F: a 64-byte vector returns whole in ZMM0 */
                int va0 = zc_alloc_temp(c);
                ir_emit_lea(c, va0, BE(c)->fp_reg, struct_offset);
                ir_emit(c, (Instr){.op = OP_V512_LOAD, .temp_dest = (uint32_t)VREG_F0,
                                   .temp_src1 = (uint32_t)va0, .temp_src2 = TEMP_NONE,
                                   .flags_out = 0xFF, .flags_in = 0xFF});
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            } else if (!uses_sret && zero_cc_abi_vec256_in_ymm_cur(c, &sym->type)) {
                /* System V AMD64 + AVX: a 32-byte vector returns whole in YMM0 */
                int va0 = zc_alloc_temp(c);
                ir_emit_lea(c, va0, BE(c)->fp_reg, struct_offset);
                ir_emit(c, (Instr){.op = OP_V256_LOAD, .temp_dest = (uint32_t)VREG_F0,
                                   .temp_src1 = (uint32_t)va0, .temp_src2 = TEMP_NONE,
                                   .flags_out = 0xFF, .flags_in = 0xFF});
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            } else if (!uses_sret && sym->type.tag == TYPE_USER_0 && sym->type.size == 16 &&
                       zero_cc_type_is_vector(&sym->type) &&
                       (zc_target_traits(c)->pass_large_struct_by_value_on_stack || zc_a64_abi_vec128(c, &sym->type))) {
                /* SysV XMM0 or AAPCS64 q0 holds the complete short vector. */
                int va0 = zc_alloc_temp(c);
                ir_emit_lea(c, va0, BE(c)->fp_reg, struct_offset);
                ir_emit_vload(c, (uint32_t)VREG_F0, (uint32_t)va0);
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            } else if (!uses_sret && sym->type.size <= 16) {
                /* System V AMD64 ABI: 9-16 byte struct returned across rax and rdx
                 * Canonical secondary value register: VREG_2 maps to rdx/x1/a1
                 * via regalloc_get_reg_for_temp. */
                if (zc_target_traits(c)->struct_units_split_fp &&
                    (zc_struct_unit_is_fp(&sym->type, 0) || zc_struct_unit_is_fp(&sym->type, 1))) {
                    /* Sprint 158: SSE/SSEup 9-16B struct return (System V
                     * return rule): SSE class (both units FP) -> XMM0+XMM1;
                     * SSEup -> the FP unit in XMM0 and the integral unit in
                     * RAX (VREG_0) - the integer half of a RETURN is always
                     * RAX (the by-position RAX/RDX split is the ARGUMENT
                     * rule; using RDX here broke gcc interop and the mixed
                     * consumer paths, c-torture pr92904 f12). */
                    bool u0fp = zc_struct_unit_is_fp(&sym->type, 0);
                    bool u1fp = zc_struct_unit_is_fp(&sym->type, 1);
                    if (u0fp) {
                        int a0 = zc_alloc_temp(c);
                        ir_emit_lea(c, a0, BE(c)->fp_reg, struct_offset);
                        ir_emit_vloadsd(c, (uint32_t)VREG_F0, (uint32_t)a0);
                    } else {
                        ir_emit_load(c, VREG_0, BE(c)->fp_reg, struct_offset);
                    }
                    if (sym->type.size > 8) {
                        if (u1fp) {
                            int a1 = zc_alloc_temp(c);
                            ir_emit_lea(c, a1, BE(c)->fp_reg, struct_offset + 8);
                            ir_emit_vloadsd(c, (uint32_t)(u0fp ? VREG_F1 : VREG_F0), (uint32_t)a1);
                        } else {
                            ir_emit_load(c, VREG_0, BE(c)->fp_reg, struct_offset + 8);
                        }
                    }
                    ir_emit_jmp(c, c->lowering.epilogue_label);
                    return;
                }
                // 1. Load lower 8 bytes into rax (VREG_0) via IR
                ir_emit_load(c, VREG_0, BE(c)->fp_reg, struct_offset);

                // 2. Load upper 8 bytes into rdx (VREG_2) via IR
                ir_emit_load(c, VREG_2, BE(c)->fp_reg, struct_offset + 8);

                // 3. Jump to epilogue (which will emit leave; ret)
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            }

            /* System V AMD64 ABI: >16 byte struct returned via hidden pointer (sret) */
            /* RDI contains the hidden pointer to caller's buffer */
            else {
                ZeroCCFunction *cur_fn = zero_cc_get_current_fn(c);
                int32_t sret_off = cur_fn ? cur_fn->sret_stack_offset : 0;

                /* Load hidden pointer directly into VREG_0 (RAX) from stack slot (RDI saved at -sret_off) */
                ir_emit_load(c, VREG_0, BE(c)->fp_reg, -sret_off);

                /* Store each 8-byte chunk to [hidden_ptr + i*8] */
                const size_t csz = zc_target_is_32bit(c) ? 4 : 8; int num_chunks = (int)((sym->type.size + csz - 1) / csz);
                for (int i = 0; i < num_chunks; i++) {
                    size_t rem = sym->type.size - (size_t)i * csz;
                    int chunk_temp = zc_alloc_temp(c);
                    int addr_temp;
                    if (i == 0) {
                        addr_temp = zc_alloc_temp(c);
                        ir_emit_load(c, addr_temp, BE(c)->fp_reg, -sret_off);
                    } else {
                        int base_temp = zc_alloc_temp(c);
                        ir_emit_load(c, base_temp, BE(c)->fp_reg, -sret_off);
                        int off_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, off_temp, (int)(i * csz));
                        addr_temp = zc_alloc_temp(c);
                        ir_emit_add(c, addr_temp, base_temp, off_temp);
                    }

                    /* Load chunk from local stack: local offset is -(sym->stack_offset - i*8) */
                    int32_t chunk_stack_off = -(sym->stack_offset - (int)(i * csz));
                    if (rem >= 8 && csz == 8) {
                        ir_emit_load(c, chunk_temp, BE(c)->fp_reg, chunk_stack_off);
                        ir_emit_store_64(c, chunk_temp, addr_temp);
                    } else if (rem >= 4) {
                        int src_addr = zc_alloc_temp(c);
                        ir_emit_lea(c, src_addr, TEMP_NONE, chunk_stack_off);
                        ir_emit_load_32(c, chunk_temp, src_addr);
                        ir_emit_store_32(c, chunk_temp, addr_temp);
                    } else if (rem >= 2) {
                        int src_addr = zc_alloc_temp(c);
                        ir_emit_lea(c, src_addr, TEMP_NONE, chunk_stack_off);
                        ir_emit_load_16(c, chunk_temp, src_addr);
                        ir_emit_store_16(c, chunk_temp, addr_temp);
                    } else {
                        int src_addr = zc_alloc_temp(c);
                        ir_emit_lea(c, src_addr, TEMP_NONE, chunk_stack_off);
                        ir_emit_load_byte(c, chunk_temp, src_addr);
                        ir_emit_store_byte(c, chunk_temp, addr_temp);
                    }
                }

                /* Sprint 527: outbound 80-bit conversion of LD members
                 * in the caller's sret buffer. */
                if (cur_fn && !cur_fn->is_ms_abi && zc_type_has_ld_member(&sym->type)) {
                    int hp = zc_alloc_temp(c);
                    ir_emit_load(c, hp, BE(c)->fp_reg, -sret_off);
                    zc_convert_ld_members(c, hp, &sym->type, true);
                }
                /* Return hidden pointer in RAX (VREG_0) */
                ir_emit_load(c, VREG_0, BE(c)->fp_reg, -sret_off);
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            }
        }

        /* Global struct/union return (`return x;` where x is a file-scope
         * struct): the local-ident branch above only sees function-scope
         * symbols, so a 9-16B global struct would fall through to the
         * generic path and return only its first 8 bytes in VREG_0
         * (c-torture pr60017). Load the full register pair / sret chunks
         * directly from the global. */
        ZeroCCGlobalVar *gsym = (ret_expr && ret_expr->tag == NODE_IDENT) ? find_global_var(c, ret_expr->s.str) : NULL;
        if (gsym && (gsym->type.tag == TYPE_STRUCT || gsym->type.tag == TYPE_UNION) &&
            gsym->type.size > 0) {
            int gaddr = zc_alloc_temp(c);
            if (gsym->is_tls && !c->jit.mode) ir_emit_tls_lea(c, gaddr, gsym->name);
            else ir_emit_mov_global(c, gaddr, gsym->name);
            if ((gsym->type.size <= 16 || (cur_fn2 && !cur_fn2->is_variadic && zc_a32_hfa_return(c, &gsym->type, NULL, NULL))) &&
                !zero_cc_abi_type_uses_sret(c, &gsym->type)) {
                zc_emit_ret_regs_from(c, &gsym->type, gaddr);
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            }
            /* >16B: sret chunk copy into the caller's hidden-pointer buffer */
            ZeroCCFunction *gf = zero_cc_get_current_fn(c);
            int32_t gs_off = gf ? gf->sret_stack_offset : 0;
            int g_chunks = (int)((gsym->type.size + 7) / 8);
            if (zc_target_is_32bit(c)) {
                /* Sprint 428: 32-bit targets copy 4-byte words, then the tail bytes
                 * (8-byte chunks over-ran and left odd words unwritten). */
                for (size_t o = 0; o < gsym->type.size; ) {
                    size_t step = (gsym->type.size - o >= 4) ? 4 : 1;
                    int s_base = gaddr;
                    if (o > 0) {
                        int s_off = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, s_off, (int)o);
                        s_base = zc_alloc_temp(c);
                        ir_emit_add(c, s_base, gaddr, s_off);
                    }
                    int d_base = zc_alloc_temp(c);
                    ir_emit_load(c, d_base, BE(c)->fp_reg, -gs_off);
                    int d_addr = d_base;
                    if (o > 0) {
                        int d_off = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, d_off, (int)o);
                        d_addr = zc_alloc_temp(c);
                        ir_emit_add(c, d_addr, d_base, d_off);
                    }
                    int gchunk = zc_alloc_temp(c);
                    if (step == 4) { ir_emit_load_32(c, gchunk, s_base); ir_emit_store_32(c, gchunk, d_addr); }
                    else { ir_emit_load_byte(c, gchunk, s_base); ir_emit_store_byte(c, gchunk, d_addr); }
                    o += step;
                }
                g_chunks = 0;
            }
            for (int i = 0; i < g_chunks; i++) {
                int s_base = gaddr;
                if (i > 0) {
                    int s_off = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, s_off, i * 8);
                    s_base = zc_alloc_temp(c);
                    ir_emit_add(c, s_base, gaddr, s_off);
                }
                int d_base = zc_alloc_temp(c);
                ir_emit_load(c, d_base, BE(c)->fp_reg, -gs_off);
                if (i > 0) {
                    int d_off = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, d_off, i * 8);
                    int d_addr = zc_alloc_temp(c);
                    ir_emit_add(c, d_addr, d_base, d_off);
                    int gchunk = zc_alloc_temp(c);
                    ir_emit_deref(c, gchunk, s_base);
                    ir_emit_store_64(c, gchunk, d_addr);
                } else {
                    int gchunk = zc_alloc_temp(c);
                    ir_emit_deref(c, gchunk, s_base);
                    ir_emit_store_64(c, gchunk, d_base);
                }
            }
            if (gf && !gf->is_ms_abi && zc_type_has_ld_member(&gsym->type)) {
                int hp = zc_alloc_temp(c);
                ir_emit_load(c, hp, BE(c)->fp_reg, -gs_off);
                zc_convert_ld_members(c, hp, &gsym->type, true);
            }
            ir_emit_load(c, VREG_0, BE(c)->fp_reg, -gs_off);
            ir_emit_jmp(c, c->lowering.epilogue_label);
            return;
        }

        int result_temp = lower_expr(c, arena, node->left);
        ZeroCCFunction *cur_fn = zero_cc_get_current_fn(c);
        TypeInfo *ret_expr_ti = ast_node_get_typeinfo(c, ret_expr);
        if (cur_fn && zc_ext80_exp_type(c, ret_expr_ti) && !cur_fn->return_type.is_complex &&
            !zc_zt_is_quad(c, &cur_fn->return_type) && !cur_fn->return_type.is_decimal)
            result_temp = zc_ext80_exp_to_zt(c, result_temp, &cur_fn->return_type);
        if (cur_fn && zc_zt_is_quad(c, &cur_fn->return_type)) {
            /* __float128 return (quad model): the whole 16-byte value
             * rides in xmm0 alone (SSE+SSEUP, gcc's System V ABI). An
             * address-form result loads directly; a scalar result
             * converts through the tf helpers first. */
            int qaddr;
            if (zc_ext80_exp_type(c, ret_expr_ti)) {
                qaddr = zc_ext80_as_quad(c, result_temp);
            } else if (zc_ti_is_quad(c, ret_expr_ti)) {
                qaddr = result_temp;
            } else if (c->expr.is_float) {
                qaddr = (ret_expr_ti && ret_expr_ti->kind == TYPE_KIND_FLOAT)
                            ? zc_emit_f128_from_float(c, result_temp)
                            : zc_emit_f128_from_double(c, result_temp);
            } else {
                qaddr = zc_emit_f128_from_int(c, result_temp, ret_expr_ti);
            }
            ir_emit_vload(c, (uint32_t)VREG_F0, (uint32_t)qaddr);
            c->expr.is_float = 0;
            ir_emit_jmp(c, c->lowering.epilogue_label);
            return;
        }
        if (zc_ti_is_quad(c, ret_expr_ti)) {
            /* Quad source, non-quad return type (the quad-return case
             * returned above): convert to the return type's value
             * form; the generic tail then moves it like any scalar
             * result. */
            ZeroCCType rtq = zero_cc_get_current_fn_ret_type(c);
            result_temp = zc_f128_convert_from_zt(c, result_temp, &rtq);
        }
        if (zc_dec_active(c) && cur_fn) {
            int rw = zc_dec_width_zt(&cur_fn->return_type);
            int sw = zc_dec_width_ti(ret_expr_ti);
            if (rw) {
                /* Decimal return: the value rides xmm0 (D32 in the low
                 * 32 bits, D64 as the full register, D128 as the whole
                 * 16-byte register — SSE+SSEUP). */
                int val = result_temp;
                if (sw != rw) val = zc_dec_from_value(c, result_temp, ret_expr_ti, rw);
                if (rw == 32) {
                    /* Slot past the callee-save reserve (see
                     * zc_dec_frame_slot in lowering/expr.c). */
                    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
                        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    int32_t rslot = c->loc.stack_frame;
                    ir_emit_store(c, (uint32_t)val, BE(c)->fp_reg, -rslot);
                    int sa = zc_alloc_temp(c);
                    ir_emit_lea(c, (uint32_t)sa, BE(c)->fp_reg, -rslot);
                    ir_emit_vloadsd(c, (uint32_t)VREG_F0, (uint32_t)sa);
                } else if (rw == 64) {
                    ir_emit_fmov(c, (uint32_t)VREG_F0, (uint32_t)val);
                } else {
                    ir_emit_vload(c, (uint32_t)VREG_F0, (uint32_t)val);
                }
                c->expr.is_float = 0;
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            }
            if (sw) {
                /* Decimal source, non-decimal return type. */
                ZeroCCType rtq = zero_cc_get_current_fn_ret_type(c);
                result_temp = zc_dec_to_value_zt(c, result_temp, sw, &rtq);
            }
        }
        if (ret_expr_ti && ret_expr_ti->kind == TYPE_KIND_COMPLEX) {
            bool r_fp = ret_expr_ti->details.array.base && type_is_floating(ret_expr_ti->details.array.base);
            size_t r_esz = ret_expr_ti->details.array.base ? type_size(ret_expr_ti->details.array.base) : 8;
            bool ret_float = (cur_fn &&
                              (cur_fn->return_type.tag == TYPE_FLOAT ||
                               cur_fn->return_type.tag == TYPE_DOUBLE ||
                               cur_fn->return_type.is_long_double));
            if (r_fp) {
                int rt = zc_alloc_temp(c);
                if (r_esz == 4) ir_emit_vloadss(c, (uint32_t)rt, (uint32_t)result_temp);
                else ir_emit_vloadsd(c, (uint32_t)rt, (uint32_t)result_temp);
                if (ret_float) {
                    /* Sprint 115m: a `float` return narrows the real part to
                     * the ABI float pattern in the low 32 of xmm0. */
                    if (cur_fn->return_type.tag == TYPE_FLOAT) {
                        ir_emit_cvtsd2ss(c, (uint32_t)VREG_F0, (uint32_t)rt);
                    } else {
                        ir_emit_fmov(c, (uint32_t)VREG_F0, (uint32_t)rt);
                    }
                    c->expr.is_float = 1;
                } else {
                    ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = VREG_0,
                        .temp_src1 = rt, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                    c->expr.is_float = 0;
                }
            } else {
                int rt = zc_alloc_temp(c);
                if (r_esz == 1) ir_emit_load_byte(c, rt, result_temp);
                else if (r_esz == 2) ir_emit_load_16(c, rt, result_temp);
                else if (r_esz == 4) ir_emit_load_32(c, rt, result_temp);
                else ir_emit_deref(c, rt, result_temp);
                if (ret_float) {
                    if (cur_fn->return_type.tag == TYPE_FLOAT)
                        ir_emit_cvttsd2ss(c, (uint32_t)VREG_F0, (uint32_t)VREG_F0);
                    else
                        ir_emit_cvtsi2sd(c, (uint32_t)VREG_F0, (uint32_t)rt);
                    if (cur_fn->return_type.tag != TYPE_FLOAT)
                        c->expr.is_float = 1;
                    else
                        c->expr.is_float = 0;
                } else {
                    ir_emit_mov_reg(c, VREG_0, rt);
                    c->expr.is_float = 0;
                }
            }
            ir_emit_jmp(c, c->lowering.epilogue_label);
            return;
        }
        {
            ZeroCCType fn_ret = zero_cc_get_current_fn_ret_type(c);
            if (zero_cc_abi_vec512_in_zmm_cur(c, &fn_ret) && !c->expr.is_float) {
                /* System V AMD64 + AVX-512F: a 64-byte vector returns whole in ZMM0 */
                ir_emit(c, (Instr){.op = OP_V512_LOAD, .temp_dest = (uint32_t)VREG_F0,
                                   .temp_src1 = (uint32_t)result_temp, .temp_src2 = TEMP_NONE,
                                   .flags_out = 0xFF, .flags_in = 0xFF});
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            }
            if (zero_cc_abi_vec256_in_ymm_cur(c, &fn_ret) && !c->expr.is_float) {
                /* System V AMD64 + AVX: a 32-byte vector returns whole in YMM0 */
                ir_emit(c, (Instr){.op = OP_V256_LOAD, .temp_dest = (uint32_t)VREG_F0,
                                   .temp_src1 = (uint32_t)result_temp, .temp_src2 = TEMP_NONE,
                                   .flags_out = 0xFF, .flags_in = 0xFF});
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            }
            if ((fn_ret.tag == TYPE_USER_0 && zero_cc_type_is_vector(&fn_ret)) &&
                fn_ret.size <= 16 && !c->expr.is_float && !zero_cc_abi_type_uses_sret(c, &fn_ret)) {
                /* Vector return value (call / builtin / cast / binop / compound
                 * literal): the expression lowered to the address of a 16/8B
                 * stack object; load the 8-byte chunks into the register pair. */
                if (fn_ret.size == 16 && (zc_target_traits(c)->pass_large_struct_by_value_on_stack ||
                                          zc_a64_abi_vec128(c, &fn_ret))) {
                    /* SysV XMM0 or AAPCS64 q0 holds the complete short vector. */
                    ir_emit_vload(c, (uint32_t)VREG_F0, (uint32_t)result_temp);
                    ir_emit_jmp(c, c->lowering.epilogue_label);
                    return;
                }
                /* Load both chunks into temps first and move them into the return
                 * registers last: the pinned return register has no later use, so
                 * the allocator may hand it to a later scratch temp (the high-half
                 * offset), which clobbered the low half on AArch64. */
                int ch1 = zc_alloc_temp(c);
                ir_emit_deref(c, ch1, result_temp);
                if (fn_ret.size > 8) {
                    int off = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, off, 8);
                    int a2 = zc_alloc_temp(c);
                    ir_emit_add(c, a2, result_temp, off);
                    int ch2 = zc_alloc_temp(c);
                    ir_emit_deref(c, ch2, a2);
                    ir_emit_mov_reg(c, VREG_2, ch2);
                }
                ir_emit_mov_reg(c, VREG_0, ch1);
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            }
        }
        if (cur_fn && zero_cc_abi_type_uses_sret(c, &cur_fn->return_type)) {
            /* Sprint 765: narrow/FP returned as 32-bit __int128 widens to an address-form slot first. */
            if (zc_target_is_32bit(c) && (cur_fn->return_type.tag == TYPE_INT128 || cur_fn->return_type.tag == TYPE_UINT128) && !c->expr.is_128) {
                int src_u = 0; zero_cc_expr_int_info(c, arena, node->left, &src_u);
                result_temp = c->expr.is_float ? zc_emit_fp_to_i128(c, result_temp, cur_fn->return_type.tag == TYPE_UINT128)
                    : zc_w32_i128_from_scalar(c, result_temp, c->expr.is_64 != 0, src_u != 0); c->expr.is_64 = 0;
            }
            /* Return expression (e.g., NODE_CALL or NODE_COMPOUND_LIT) evaluated to a pointer to a >16B struct buffer.
             * Copy chunks from [result_temp + i*8] to caller's sret buffer at -sret_off. */
            int32_t sret_off = cur_fn->sret_stack_offset;
            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
            c->loc.stack_frame += 8;
            int32_t src_ptr_off = c->loc.stack_frame;
            ir_emit_store(c, result_temp, BE(c)->fp_reg, -src_ptr_off);

            size_t st_size = (size_t)cur_fn->ret_struct_sz;
            const size_t csz = zc_target_is_32bit(c) ? 4 : 8; int num_chunks = (int)((st_size + csz - 1) / csz);
            for (int i = 0; i < num_chunks; i++) {
                size_t rem = st_size - (size_t)i * csz;
                int chunk_temp = zc_alloc_temp(c);
                int src_addr;
                int dst_addr;
                if (i == 0) {
                    src_addr = zc_alloc_temp(c);
                    ir_emit_load(c, src_addr, BE(c)->fp_reg, -src_ptr_off);
                    dst_addr = zc_alloc_temp(c);
                    ir_emit_load(c, dst_addr, BE(c)->fp_reg, -sret_off);
                } else {
                    int s_base = zc_alloc_temp(c);
                    ir_emit_load(c, s_base, BE(c)->fp_reg, -src_ptr_off);
                    int s_off = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, s_off, (int)(i * csz));
                    src_addr = zc_alloc_temp(c);
                    ir_emit_add(c, src_addr, s_base, s_off);

                    int d_base = zc_alloc_temp(c);
                    ir_emit_load(c, d_base, BE(c)->fp_reg, -sret_off);
                    int d_off = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, d_off, (int)(i * csz));
                    dst_addr = zc_alloc_temp(c);
                    ir_emit_add(c, dst_addr, d_base, d_off);
                }
                if (rem >= 8 && csz == 8) {
                    ir_emit_deref(c, chunk_temp, src_addr);
                    ir_emit_store_64(c, chunk_temp, dst_addr);
                } else if (rem >= 4) {
                    ir_emit_load_32(c, chunk_temp, src_addr);
                    ir_emit_store_32(c, chunk_temp, dst_addr);
                } else if (rem >= 2) {
                    ir_emit_load_16(c, chunk_temp, src_addr);
                    ir_emit_store_16(c, chunk_temp, dst_addr);
                } else {
                    ir_emit_load_byte(c, chunk_temp, src_addr);
                    ir_emit_store_byte(c, chunk_temp, dst_addr);
                }
            }
            if (!cur_fn->is_ms_abi && zc_type_has_ld_member(&cur_fn->return_type)) {
                int hp = zc_alloc_temp(c);
                ir_emit_load(c, hp, BE(c)->fp_reg, -sret_off);
                zc_convert_ld_members(c, hp, &cur_fn->return_type, true);
            }
            ir_emit_load(c, VREG_0, BE(c)->fp_reg, -sret_off);
            ir_emit_jmp(c, c->lowering.epilogue_label);
            return;
        }
        /* Struct/union return from a non-ident expression (array element,
         * deref, member, compound literal): the expression lowers to the
         * ADDRESS of the struct object - storing result_temp would put the
         * pointer in rax, and a 9-16B return also needs VREG_2. A nested
         * call already placed the value in the ABI registers/sret buffer.
         * (c-torture execute/pr82388: `return h[29];` on a 12B struct.) */
        {
            ZeroCCType fn_ret_s = zero_cc_get_current_fn_ret_type(c);
            if ((fn_ret_s.tag == TYPE_STRUCT || fn_ret_s.tag == TYPE_UNION) && fn_ret_s.size > 0) {
                if (cur_fn && !cur_fn->is_variadic && zc_a32_hfa_return(c, &fn_ret_s, NULL, NULL)) {
                    /* Sprint 830: load lanes from object address; single-word value spills first. */
                    int src = result_temp;
                    if (ret_expr->tag == NODE_UNOP && (ret_expr->aux.op == '*' || ret_expr->aux.op == TK_STAR)) src = lower_expr(c, arena, ret_expr->left);
                    else if (!ast_expr_is_struct_addr(c, arena, node->left) && fn_ret_s.size <= 4) src = zc_spill_word_addr(c, result_temp);
                    zc_emit_ret_regs_from(c, &fn_ret_s, src);
                    ir_emit_jmp(c, c->lowering.epilogue_label);
                    return;
                }
                if (ret_expr->tag == NODE_CALL) {
                    ir_emit_jmp(c, c->lowering.epilogue_label);
                    return;
                }
                if (ret_expr->tag == NODE_UNOP &&
                    (ret_expr->aux.op == '*' || ret_expr->aux.op == TK_STAR) &&
                    fn_ret_s.size > 8 && fn_ret_s.size <= 16) {
                    /* `return *p;` on a 9-16B struct: the deref lowering
                     * only loads the first 8 bytes into result_temp; load
                     * the full ABI pair straight from the pointee. */
                    int ptr_t = lower_expr(c, arena, ret_expr->left);
                    zc_emit_ret_regs_from(c, &fn_ret_s, ptr_t);
                    ir_emit_jmp(c, c->lowering.epilogue_label);
                    return;
                }
                if (ast_expr_is_struct_addr(c, arena, node->left)) {
                    if (fn_ret_s.size <= (zc_target_is_32bit(c) ? 4 : 8)) {
                        ir_emit_deref(c, VREG_0, result_temp);
                    } else if (fn_ret_s.size <= 16) {
                        zc_emit_ret_regs_from(c, &fn_ret_s, result_temp);
                    }
                } else if (result_temp != VREG_0) {
                    ir_emit_mov_reg(c, VREG_0, result_temp);
                }
                ir_emit_jmp(c, c->lowering.epilogue_label);
                return;
            }
        }
        ZeroCCType fn_ret_type = zero_cc_get_current_fn_ret_type(c);
        int final_float_temp = result_temp;
        if (!c->expr.is_float) {
            if (zc_target_is_32bit(c) && c->expr.is_64 &&
                fn_ret_type.tag != TYPE_INT64 && fn_ret_type.tag != TYPE_UINT64) {
                int trunc_t = zc_alloc_temp(c);
                ir_emit_trunc64_32(c, trunc_t, result_temp);
                result_temp = trunc_t;
                c->expr.is_64 = 0;
            }
            /* C99 width semantics: truncate/extend the result to the declared
             * return width (e.g. `return a + a;` from an `int` function must
             * wrap to 32 bits, not return the 64-bit residue). */
            if (fn_ret_type.tag != TYPE_FLOAT && fn_ret_type.tag != TYPE_DOUBLE) {
                zero_cc_emit_int_extend(c, result_temp, &fn_ret_type);
            }
            /* Move result to rax if not already there - emit IR */
            if (result_temp != VREG_0) {
                ir_emit_mov_reg(c, VREG_0, result_temp);
            }
            /* If function returns float/double, convert int to float
             * (u64-aware: cvtsi2sd misreads unsigned 64-bit sources). */
            if (fn_ret_type.tag == TYPE_FLOAT || fn_ret_type.tag == TYPE_DOUBLE) {
                ZeroCCASTNode *ret_node = zero_cc_ast_get(arena, node->left);
                TypeInfo *src_ti = ret_node ? ast_node_get_typeinfo(c, ret_node) : NULL;
                final_float_temp = zc_emit_int_to_fp(c, result_temp, src_ti, fn_ret_type.tag == TYPE_FLOAT);
            }
        } else {
            /* Expression is float/double. If function returns integer, convert float to int */
            if (fn_ret_type.tag != TYPE_FLOAT && fn_ret_type.tag != TYPE_DOUBLE) {
                int int_res;
                if (fn_ret_type.tag == TYPE_BOOL) int_res = lower_bool_from_double(c, result_temp);
                else {
                    int_res = zc_alloc_temp(c);
                    ir_emit_cvttsd2si(c, (uint32_t)int_res, (uint32_t)result_temp);
                }
                zero_cc_emit_int_extend(c, int_res, &fn_ret_type);
                ir_emit_mov_reg(c, VREG_0, int_res);
                c->expr.is_float = 0;
            }
        }
        /* Float result must be in the FP return register (xmm0/d0/fa0).
         * VREG_F0 (temp 0) always maps to physical register 0, which the FP
         * emitters treat as the FP return register, so move the result there
         * when the computed value lives in another FP temp. */
        if (c->expr.is_float) {
            if (fn_ret_type.tag == TYPE_FLOAT) {
                /* Sprint 115m: `float` return - narrow the model double into
                 * the low 32 bits of xmm0 (the ABI float pattern). Valid
                 * in-place (final_float_temp == VREG_F0) too. */
                ir_emit_cvttsd2ss(c, (uint32_t)VREG_F0, (uint32_t)final_float_temp);
            } else if (zc_zt_is_quad(c, &fn_ret_type)) {
                /* __float128 / _Float128 / _Float64x return: 16 bytes in
                 * xmm0:xmm1 (VREG_F0:VREG_F1), matching gcc's System V ABI.
                 * Low 8 bytes (the double value model) in xmm0, high 8
                 * bytes (zero) in xmm1. Store zero to a frame slot via an
                 * integer store (so the temp stays in a GPR), then load it
                 * into VREG_F1 as an FP value. */
                if (final_float_temp != VREG_F0)
                    ir_emit_fmov(c, (uint32_t)VREG_F0, (uint32_t)final_float_temp);
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += 8;
                int32_t zero_off = c->loc.stack_frame;
                int zero_tmp = zc_alloc_temp(c);
                ir_emit_mov_imm(c, zero_tmp, 0);
                ir_emit_store(c, (uint32_t)zero_tmp, BE(c)->fp_reg, -zero_off);
                ir_emit_fload(c, (uint32_t)VREG_F1, TEMP_NONE, -zero_off);
            } else { if (final_float_temp != VREG_F0) ir_emit_fmov(c, (uint32_t)VREG_F0, (uint32_t)final_float_temp); /* 524: LD also ST0 */
                if (fn_ret_type.is_long_double && c->tgt.isa == ISA_X86_64 && !c->is_win64_abi && !(cur_fn && cur_fn->is_ms_abi)) {
                    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 32;
                    int32_t model_off = c->loc.stack_frame;
                    ir_emit_fstore(c, (uint32_t)final_float_temp, TEMP_NONE, -model_off);
                    zc_x87_ld_to_st0(c, -model_off, -(model_off - 16));
                }
            }
        }
    } else {
        /* Bare `return;`. In a void function this is the normal shape. In a
         * non-void function it is the C89 gnu89 leniency accepted with a
         * warning (see stmt_handle_return) - return 0 for scalar types so
         * the value is deterministic (c-torture 920415-1). */
        ZeroCCFunction *br_fn = zero_cc_get_current_fn(c);
        if (br_fn && br_fn->return_type.tag != TYPE_VOID &&
            br_fn->return_type.tag != TYPE_STRUCT &&
            br_fn->return_type.tag != TYPE_UNION &&
            br_fn->return_type.tag != TYPE_USER_0 &&
            !zero_cc_type_is_complex(&br_fn->return_type)) {
            ir_emit_mov_imm(c, VREG_0, 0);
        }
        c->expr.is_float = 0;
    }
    ir_emit_jmp(c, c->lowering.epilogue_label);
}

/* Emit return jumps after IR-to-MC */
void emit_return_jumps(ZeroCCCompiler *c) {
    (void)c;
}

/* =========================================================================
 * Main Statement Dispatcher
 * ========================================================================= */

void lower_node(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    if (ref == AST_NULL) return;
    ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
    if (!node) return;
    if (node->line > 0) {
        c->lex.current_line = node->line;
        c->lex.current_col = (uint16_t)node->col;
    }
    switch (node->tag) {
        case NODE_BLOCK: {
            if (c->lowering.inlining.active_depth > 0) {
                lower_stmt_block(c, arena, node->left);
                break;
            }
            /* Block scope (C11 6.2.1): a statement in this list sees the
             * declarations made before it in this block plus everything in
             * enclosing scope - not the block's own declarations made after
             * it (a name redeclared later in a nested sibling block would
             * otherwise shadow earlier references in the flat latest-wins
             * table).  Start the list at the entry bound (aux.alt - 1, or
             * the enclosing bound when larger) and let each lowered
             * declaration raise it; on exit restore the entry bound - the
             * block's own declarations were marked scope-ended below, so
             * later outer statements skip them. */
            int32_t saved_bound = c->loc.lookup_bound;
            int32_t entry_bound = (node->aux.alt != 0) ? (int32_t)(node->aux.alt - 1) : saved_bound;
            int32_t list_bound = (saved_bound < 0) ? entry_bound : ((entry_bound > saved_bound) ? entry_bound : saved_bound);
            c->loc.lookup_bound = list_bound;
            lower_stmt_block(c, arena, node->left);
            c->loc.lookup_bound = list_bound;
            /* C11 6.2.1 scope end: this block's own declarations (indices
             * [aux.alt-1, aux.step-2]) go out of scope at the closing brace.
             * The flat latest-wins table + single numeric bound cannot
             * express that for shadowed names (an outer-scope reference
             * before or after the block would still resolve to the inner
             * declaration), so mark them and let zero_cc_find_local skip
             * them.  Index-based access (lowering_local_sym, the prologue /
             * epilogue static-local mirrors) is unaffected. */
            if (node->aux.alt != 0 && node->aux.step != 0 && node->aux.step > node->aux.alt) {
                for (size_t si = node->aux.alt - 1; si + 1 < node->aux.step && si < c->loc.count; si++) {
                    c->loc.syms[si].scope_ended = true;
                }
            }
            break;
        }
        case NODE_EXPR_STMT:
            lower_stmt_expr(c, arena, node);
            break;
        case NODE_ASM:
            lower_asm_stmt(c, arena, node);
            break;
        case NODE_DECL:
            /* If this is a function definition (has body in right), lower the body */
            if (!(node->flags & NODE_DECL_IS_VLA) && node->right != AST_NULL) {
                lower_stmt_block(c, arena, node->right);
            } else {
                /* C initializers see their own declaration. GNU __auto_type
                 * instead keeps the new name out of its initializer. */
                int32_t pre_bound = c->loc.lookup_bound;
                if ((node->flags & NODE_DECL_GNU_AUTO) && node->aux.step != 0) {
                    c->loc.lookup_bound = (int32_t)node->aux.step - 1;
                } else if (pre_bound >= 0 && node->aux.step != 0 &&
                    (int32_t)node->aux.step > pre_bound) {
                    c->loc.lookup_bound = (int32_t)node->aux.step;
                }
                lower_stmt_decl(c, arena, node);
                if (node->flags & NODE_DECL_GNU_AUTO) c->loc.lookup_bound = pre_bound;
                if (c->loc.lookup_bound >= 0 && node->aux.step != 0) {
                    if ((int32_t)node->aux.step > c->loc.lookup_bound) {
                        c->loc.lookup_bound = (int32_t)node->aux.step;
                    }
                }
            }
            break;
        case NODE_STATIC_ASSERT:
            lower_stmt_static_assert(c, arena, node);
            break;
        case NODE_RETURN:
            lower_stmt_return(c, arena, node);
            break;
        case NODE_IF:
            lower_stmt_if(c, arena, node);
            break;
        case NODE_WHILE:
            lower_stmt_while(c, arena, node);
            break;
        case NODE_DO_WHILE:
            lower_stmt_do_while(c, arena, node);
            break;
        case NODE_FOR:
            lower_stmt_for(c, arena, node);
            break;
        case NODE_SWITCH:
            lower_stmt_switch(c, arena, node);
            break;
        case NODE_CASE:
            if (node->aux.alt) ir_emit_label(c, (uint32_t)node->aux.alt);
            if (node->right != AST_NULL) lower_node(c, arena, node->right);
            break;
        case NODE_DEFAULT:
            if (node->aux.alt) ir_emit_label(c, (uint32_t)node->aux.alt);
            if (node->left != AST_NULL) lower_node(c, arena, node->left);
            break;
        case NODE_BREAK:
            lower_stmt_break(c, arena);
            break;
        case NODE_CONTINUE:
            lower_stmt_continue(c, arena);
            break;
        case NODE_LABEL:
            lower_stmt_label(c, arena, node);
            break;
        case NODE_GOTO:
            lower_stmt_goto(c, arena, node);
            break;
        default:
            break;
    }
}

