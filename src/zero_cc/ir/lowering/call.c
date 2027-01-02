/* AST Lowering - Call and ABI Lowering (AST to IR) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/addr_mat.h"
#include "zero_cc/ir/lowering/a64_pair.h"
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/sysv_call.h"
#include "zero_cc/ir/lowering/abi_call_arg.h"
#include "zero_cc/ir/lowering/call_conv.h"
#include "zero_cc/ir/lowering/abi_value_layout.h"
#include "zero_cc/ir/lowering/cx_half_abi.h"
#include "zero_cc/ir/lowering/a64_var_hfa_lower.h"
#include "zero_cc/ir/lowering/a64_hfa_ret.h"
#include "zero_cc/ir/lowering/call_fp_slots.h"
#include "zero_cc/ir/lowering/a32_vfp_groups.h"
#include "zero_cc/ir/lowering/x87_ext80_complex.h"
#include "zero_cc/ir/lowering/a32_soft_call.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"

/* Sprint 158 (System V memory args, x86-64): a >16B by-value struct arg occupies ceil(size/8) contiguous
 * call-stack slots. Up to this many chunks are emitted as ordinary per-chunk stack args (reusing the
 * existing push machinery); larger values use a single range entry (is_fp=4) that the call emitters block-
 * copy (c-torture execute/pr23135 passes a 128KB struct = 16K chunks). 32 chunks = 256B. */
#define ABI_MAX_INLINE_MEM_CHUNKS 32

/* zero_cc_resolve_callee: what a called name means here. */
#include "zero_cc/ir/lowering/callee_resolve.h"
#include "zero_cc/ir/lowering/rv64_u32.h"

/* Splice caller's trailing variadic argument AST list in place of __builtin_va_arg_pack() and replace
 * __builtin_va_arg_pack_len() with va_pack_len inside an inlined variadic function body. */
static void zc_ast_splice_va_arg_pack(ZeroCCASTArena *arena, ASTRef ref,
                                      ASTRef va_pack_head, int va_pack_len, int depth) {
again:
    if (!arena || ref == AST_NULL || depth > 128) return;
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return;

    if (n->tag == NODE_CALL && n->left != AST_NULL) {
        ZeroCCASTNode *cal = zero_cc_ast_get(arena, n->left);
        if (cal && cal->tag == NODE_IDENT && cal->s.str &&
            strcmp(cal->s.str, "__builtin_va_arg_pack_len") == 0) {
            n->tag = NODE_INT;
            n->int_val = va_pack_len;
            n->left = AST_NULL;
            n->right = AST_NULL;
            ref = n->next; /* siblings iterate: depth counts nesting only */
            goto again;
        }
        /* Check argument list of this call for __builtin_va_arg_pack() */
        ASTRef prev_arg = AST_NULL;
        ASTRef cur_arg = n->right;
        while (cur_arg != AST_NULL) {
            ZeroCCASTNode *an = zero_cc_ast_get(arena, cur_arg);
            if (!an) break;
            ASTRef next_arg = an->next;
            bool is_pack = false;
            if (an->tag == NODE_CALL && an->left != AST_NULL) {
                ZeroCCASTNode *acal = zero_cc_ast_get(arena, an->left);
                if (acal && acal->tag == NODE_IDENT && acal->s.str &&
                    strcmp(acal->s.str, "__builtin_va_arg_pack") == 0) {
                    is_pack = true;
                }
            }
            if (is_pack) {
                ASTRef pack_copy = (va_pack_head != AST_NULL) ?
                    zero_cc_ast_clone(arena, va_pack_head, arena) : AST_NULL;
                n = zero_cc_ast_get(arena, ref);
                if (pack_copy != AST_NULL) {
                    ASTRef tail = pack_copy;
                    while (tail != AST_NULL) {
                        ZeroCCASTNode *tn = zero_cc_ast_get(arena, tail);
                        if (!tn || tn->next == AST_NULL) {
                            if (tn) tn->next = next_arg;
                            break;
                        }
                        tail = tn->next;
                    }
                    if (prev_arg == AST_NULL) {
                        if (n) n->right = pack_copy;
                    } else {
                        ZeroCCASTNode *pn = zero_cc_ast_get(arena, prev_arg);
                        if (pn) pn->next = pack_copy;
                    }
                    prev_arg = tail;
                } else {
                    if (prev_arg == AST_NULL) {
                        if (n) n->right = next_arg;
                    } else {
                        ZeroCCASTNode *pn = zero_cc_ast_get(arena, prev_arg);
                        if (pn) pn->next = next_arg;
                    }
                }
                cur_arg = next_arg;
                continue;
            }
            zc_ast_splice_va_arg_pack(arena, cur_arg, va_pack_head, va_pack_len, depth + 1);
            prev_arg = cur_arg;
            cur_arg = next_arg;
        }
        n = zero_cc_ast_get(arena, ref);
        if (!n) return;
        ref = n->next;
        goto again;
    }

    ASTRef l = n->left;
    ASTRef r = n->right;
    ASTRef nx = n->next;
    uint32_t tag = n->tag;
    ASTRef alt = n->aux.alt;
    ASTRef step = n->aux.step;
    if (l != AST_NULL) zc_ast_splice_va_arg_pack(arena, l, va_pack_head, va_pack_len, depth + 1);
    if (r != AST_NULL) zc_ast_splice_va_arg_pack(arena, r, va_pack_head, va_pack_len, depth + 1);
    if ((tag == NODE_IF || tag == NODE_TERNARY || tag == NODE_FOR) && alt != AST_NULL) {
        zc_ast_splice_va_arg_pack(arena, alt, va_pack_head, va_pack_len, depth + 1);
    }
    if (tag == NODE_FOR && step != AST_NULL) {
        zc_ast_splice_va_arg_pack(arena, step, va_pack_head, va_pack_len, depth + 1);
    }
    ref = nx;
    goto again;
}
/* Parameter types of the libm function behind a __builtin_ alias; also says
 * where a long double result comes back. Returns the parameter count, 0 when
 * `name` is not in the table. */
static int lower_call_libm_params(const ZeroCCCompiler *c, const char *name,
                                  ZeroCCType *params, bool *x87_ret, bool *quad_ret) {
    char width = 'd';
    const ZcBuiltinLibm *m = zc_builtin_libm(name, &width);
    if (!m) return 0;
    int n = 0;
    for (const char *p = m->sig + 1; *p && n < IR_CALL_MAX_ARGS; p++, n++) {
        char code = *p;
        ZeroCCType *t = &params[n];
        if (code == 'i' || (code == 'l' && (c->is_win64_abi || type_get_target_long_size() == 4))) {
            *t = zero_cc_type_int();
        } else if (code == 'l' || code == 'q') {
            *t = zero_cc_type_int64();
        } else if (code == 'P') {
            ZeroCCType pointee = zero_cc_type_void();
            *t = zero_cc_type_ptr(&pointee);
        } else if (code == 'F' && width == 'f') {
            *t = zero_cc_type_float();
        } else {
            *t = zero_cc_type_double();
            if ((code == 'L' || width == 'l') && !zc_long_double_is_double(c)) {
                t->size = 16;
                t->is_long_double = true;
            }
        }
    }
    if (width == 'l' && m->sig[0] == 'F') {
        *x87_ret = c->tgt.isa == ISA_X86_64;
        *quad_ret = zc_long_double_is_binary128(c);
    }
    return n;
}
/* Sprint 396: resolve a __builtin_X call name to the library function it aliases
 * (memcpy family, snprintf, FORTIFY _chk forms, general __builtin_X aliases).
 * Returns the name to call; the input name when no alias applies. */
static const char *lower_call_builtin_alias(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, const char *name) {
    if (!(name && strncmp(name, "__builtin_", 10) == 0)) return name;
    const char *base_fn = name + 10;
    if (strcmp(base_fn, "memcpy") == 0 || strcmp(base_fn, "memset") == 0 ||
        strcmp(base_fn, "memmove") == 0 || strcmp(base_fn, "memcmp") == 0 ||
        strcmp(base_fn, "memchr") == 0 ||
        strcmp(base_fn, "strlen") == 0 || strcmp(base_fn, "strcmp") == 0 ||
        strcmp(base_fn, "strncmp") == 0 || strcmp(base_fn, "strcpy") == 0 ||
        strcmp(base_fn, "strncpy") == 0 || strcmp(base_fn, "strcat") == 0 ||
        strcmp(base_fn, "strchr") == 0 || strcmp(base_fn, "strrchr") == 0 ||
        strcmp(base_fn, "strstr") == 0 || strcmp(base_fn, "strdup") == 0 ||
        strcmp(base_fn, "strndup") == 0 || strcmp(base_fn, "abort") == 0 ||
        strcmp(base_fn, "exit") == 0 || strcmp(base_fn, "malloc") == 0 ||
        strcmp(base_fn, "calloc") == 0 || strcmp(base_fn, "realloc") == 0 ||
        strcmp(base_fn, "free") == 0 || strcmp(base_fn, "printf") == 0 ||
        strcmp(base_fn, "fprintf") == 0 || strcmp(base_fn, "sprintf") == 0 ||
        strcmp(base_fn, "snprintf") == 0 || strcmp(base_fn, "puts") == 0 ||
        strcmp(base_fn, "putchar") == 0 || strcmp(base_fn, "fputc") == 0 ||
        strcmp(base_fn, "fputs") == 0 || zc_builtin_libm(base_fn, NULL)) {
        name = base_fn;
    } else if (strcmp(base_fn, "__snprintf_chk") == 0) {
        /* __builtin___snprintf_chk(s, n, flag, bos, fmt, ...):
         * evaluate flag & bos for side effects, splice them out, and lower as snprintf(s, n, fmt, ...). */
        name = "snprintf";
        ASTRef a0 = node->right;
        ZeroCCASTNode *n0 = (a0 != AST_NULL) ? zero_cc_ast_get(arena, a0) : NULL;
        ASTRef a1 = n0 ? n0->next : AST_NULL;
        ZeroCCASTNode *n1 = (a1 != AST_NULL) ? zero_cc_ast_get(arena, a1) : NULL;
        ASTRef a2 = n1 ? n1->next : AST_NULL;
        ZeroCCASTNode *n2 = (a2 != AST_NULL) ? zero_cc_ast_get(arena, a2) : NULL;
        ASTRef a3 = n2 ? n2->next : AST_NULL;
        ZeroCCASTNode *n3 = (a3 != AST_NULL) ? zero_cc_ast_get(arena, a3) : NULL;
        if (n1 && n2 && n3) {
            (void)lower_expr(c, arena, a2);
            (void)lower_expr(c, arena, a3);
            n1 = zero_cc_ast_get(arena, a1);
            n3 = zero_cc_ast_get(arena, a3);
            if (n1 && n3) n1->next = n3->next;
        }
    } else if (base_fn[0] == '_' && base_fn[1] == '_') {
        /* FORTIFY-family __builtin___X_chk(args..., bos): when bos (the LAST argument of this fixed-arity
         * family) folds to the constant -1, GCC rewrites the call to the plain X(args...) - no object-size
         * checking is possible. The bos argument is the __builtin_object_size placeholder and is dropped
         * unevaluated (GCC computes bos from the dst argument itself, so the placeholder's side effects do
         * not run twice - c-torture execute/builtins *chk.c). When bos is a known size the chk call is
         * kept. The printf family keeps its existing handling (the __snprintf_chk branch above; the rest
         * via the general alias below). */
        static const char *const chk_names[] = {
            "__memcpy_chk", "__mempcpy_chk", "__memmove_chk",
            "__memset_chk", "__strcpy_chk", "__stpcpy_chk",
            "__strcat_chk", "__strncpy_chk", "__stpncpy_chk",
            "__strncat_chk",
        };
        int chk_idx = -1;
        for (size_t ci = 0; ci < sizeof(chk_names) / sizeof(chk_names[0]); ci++) {
            if (strcmp(base_fn, chk_names[ci]) == 0) { chk_idx = (int)ci; break; }
        }
        if (chk_idx >= 0) {
            char plain_name[128];
            snprintf(plain_name, sizeof(plain_name), "%s", base_fn + 2);
            plain_name[strlen(plain_name) - 4] = '\0'; /* strip _chk */
            /* The plain name must be a known function (declared or defined); its function-table entry
             * provides STABLE name storage - the call IR records the name pointer during lowering and only
             * copies it into the reloc at codegen time, so a stack-local would dangle. */
            ZeroCCFunction *plain_fn = zero_cc_find_function(c, plain_name);
            ZeroCCASTNode *prev_n = NULL;
            ASTRef last_ref = AST_NULL;
            ASTRef a0 = node->right;
            ZeroCCASTNode *n0 = (a0 != AST_NULL) ? zero_cc_ast_get(arena, a0) : NULL;
            prev_n = n0;
            ASTRef cur_ref = n0 ? n0->next : AST_NULL;
            while (cur_ref != AST_NULL) {
                ZeroCCASTNode *cur = zero_cc_ast_get(arena, cur_ref);
                if (!cur) break;
                if (cur->next == AST_NULL) { last_ref = cur_ref; break; }
                prev_n = cur;
                cur_ref = cur->next;
            }
            int64_t bos = -2;
            if (last_ref != AST_NULL && prev_n &&
                zc_ast_const_eval(c, arena, last_ref, &bos) &&
                bos == -1 && plain_fn) {
                prev_n->next = AST_NULL; /* drop the bos placeholder */
                name = plain_fn->name;
            } else if (zero_cc_find_function(c, base_fn)) {
                name = base_fn;
            } else {
                name = chk_names[chk_idx];
            }
        } else {
            if (zero_cc_find_function(c, base_fn)) {
                name = base_fn;
            }
        }
    } else {
        /* General __builtin_X alias: when the base name X is a
         * known function (declared or defined), the builtin alias
         * calls X - GCC's behavior for the `__builtin_strpbrk` /
         * `__builtin_strcspn` / ... alias family (c-torture
         * execute/builtins).  Unknown base names keep the literal
         * `__builtin_X` symbol (implicit-declaration path), except
         * FORTIFY __X_chk aliases (__sprintf_chk, __vsprintf_chk)
         * whose library target is always X even when undeclared. */
        if (zero_cc_find_function(c, base_fn) ||
            (strncmp(base_fn, "__", 2) == 0 && strstr(base_fn, "_chk") != NULL)) {
            name = base_fn;
        }
    }
    return name;
}
/* Sprint 397: small-function inlining at a call site.  When callee_fn is an
 * inline candidate and the inlining policy allows it, expands the body in place
 * and stores the result temp in *out_temp.  Returns false when the call is not
 * inlined (the caller then lowers an ordinary call). */
static bool lower_call_try_inline(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
                                  ZeroCCFunction *callee_fn, int *out_temp) {
    if (c->opts.ext80_long_double && callee_fn) {
        /* The temporary-based inliner uses the scalar FP parameter and
         * result convention. Keep address-form extended arguments on
         * the ordinary ABI path until its frame bindings are migrated. */
        if (zc_type_has_ld_member(&callee_fn->return_type)) return false;
        for (size_t i = 0; i < callee_fn->param_count; i++)
            if (zc_type_has_ld_member(&callee_fn->param_types[i])) return false;
    }
    bool same_tu_inline = (!c->lto_mode || !callee_fn || callee_fn->owner_tu == c->tu_index);
    /* Sprint 813: nested variadic param_types lead with hidden capture/goto
     * params; inliner argument mapping would shift every user argument. */
    if (callee_fn && !callee_fn->has_tramp_pool_children && callee_fn->can_inline && callee_fn->inline_body != AST_NULL && zc_func_binds_locally(c, callee_fn) &&
        !(callee_fn->is_nested && callee_fn->is_variadic &&
          (callee_fn->nested_captured_count > 0 || callee_fn->goto_pair_count > 0)) &&
        (same_tu_inline || callee_fn->lto_can_cross_inline) &&
        c->lowering.inlining.active_depth < 4 &&
        (c->opts.opt_level >= OPT_LEVEL_O2 || (c->lto_mode && c->opts.opt_level >= OPT_LEVEL_O1) || callee_fn->is_variadic)) {
        ZeroCCASTArena *callee_arena = (ZeroCCASTArena *)callee_fn->ast_arena;
        if (callee_arena) {
            /* 1. Evaluate arguments */
            int inlined_param_temps[8];
            bool inlined_param_is_const[8];
            int64_t inlined_param_const_val[8];
            const char *inlined_param_fn_target[8] = {NULL};
            bool inlined_param_is_float[8] = {false};
            int p_idx = 0;
            ASTRef a_ref = node->right;
            while (a_ref != AST_NULL && p_idx < (int)callee_fn->param_count && p_idx < 8) {
                int64_t p_cval = 0;
                const ZeroCCType *ipt_pre = &callee_fn->param_types[p_idx];
                bool p_is_const = (c->lto_mode || c->opts.opt_level >= OPT_LEVEL_O2) && zc_lto_is_scalar_int_type(c, ipt_pre) &&
                                  zc_ast_const_eval(c, arena, a_ref, &p_cval);
                if (p_is_const) {
                    switch (ipt_pre->tag) {
                        case TYPE_BOOL:   p_cval = p_cval ? 1 : 0; break;
                        case TYPE_INT8:   p_cval = (int64_t)(int8_t)p_cval; break;
                        case TYPE_UINT8:  p_cval = (int64_t)(uint8_t)p_cval; break;
                        case TYPE_INT16:  p_cval = (int64_t)(int16_t)p_cval; break;
                        case TYPE_UINT16: p_cval = (int64_t)(uint16_t)p_cval; break;
                        case TYPE_INT32:
                        case TYPE_ENUM:   p_cval = (int64_t)(int32_t)p_cval; break;
                        case TYPE_UINT32: p_cval = (int64_t)(uint32_t)p_cval; break;
                        default: break;
                    }
                }
                inlined_param_is_const[p_idx] = p_is_const;
                inlined_param_const_val[p_idx] = p_cval;

                /* Track function pointer target for devirtualization */
                const char *arg_fn_target = NULL;
                ZeroCCASTNode *an_pre = zero_cc_ast_get(arena, a_ref);
                ZeroCCASTNode *target_an = an_pre;
                while (target_an && (target_an->tag == NODE_UNOP && (target_an->aux.op == TK_AMP || target_an->aux.op == TK_STAR))) {
                    target_an = zero_cc_ast_get(arena, target_an->left);
                }
                if (target_an && target_an->tag == NODE_IDENT && target_an->s.str) {
                    const char *cand = target_an->s.str;
                    if (zc_can_devirtualize(c, cand)) {
                        arg_fn_target = cand;
                    } else if (c->lowering.inlining.active_depth > 0) {
                        for (int ap = 0; ap < c->lowering.inlining.param_count; ap++) {
                            if (c->lowering.inlining.param_names[ap] &&
                                strcmp(cand, c->lowering.inlining.param_names[ap]) == 0 &&
                                c->lowering.inlining.param_fn_target[ap]) {
                                arg_fn_target = c->lowering.inlining.param_fn_target[ap];
                                break;
                            }
                        }
                    }
                }
                inlined_param_fn_target[p_idx] = arg_fn_target;

                int a_temp = lower_expr(c, arena, a_ref);
                /* Sprint 110: normalize 128-bit argument width. The inlined body substitutes the param
                 * temp directly, so the temp must carry the callee parameter's value representation: a
                 * narrow argument to a 128-bit param must be zext/sext to GPR128 (an in-place narrow
                 * extend would drop nothing here but the inlined body would read a garbage high half), and
                 * a 128-bit argument to a 64-bit param must truncate to the low half.
                 * `zero_cc_emit_int_extend` below only handles 1/2/4-byte params. */
                bool a_is128 = c->expr.is_128;
                c->expr.is_128 = 0;
                const ZeroCCType *ipt = &callee_fn->param_types[p_idx];
                bool p_is128 = (ipt->tag == TYPE_INT128 || ipt->tag == TYPE_UINT128);
                bool p_is_fp = (ipt->tag == TYPE_FLOAT || ipt->tag == TYPE_DOUBLE);
                bool a_is_f128 = false;
                if (zc_f128_active(c) && !zc_zt_is_quad(c, ipt)) {
                    ZeroCCASTNode *qan = zero_cc_ast_get(arena, a_ref);
                    TypeInfo *qti = qan ? ast_node_get_typeinfo(c, qan) : NULL;
                    a_is_f128 = zc_ti_is_quad(c, qti);
                }
                int a_dec_w = 0, p_dec_w = 0;
                TypeInfo *a_dec_ti = NULL;
                if (zc_dec_active(c)) {
                    ZeroCCASTNode *dan = zero_cc_ast_get(arena, a_ref);
                    a_dec_ti = dan ? ast_node_get_typeinfo(c, dan) : NULL;
                    a_dec_w = zc_dec_width_ti(a_dec_ti);
                    p_dec_w = zc_dec_width_zt(ipt);
                }
                ZeroCCASTNode *can = zero_cc_ast_get(arena, a_ref);
                TypeInfo *ca_ti = can ? ast_node_get_typeinfo(c, can) : NULL;
                if (ca_ti && ca_ti->kind == TYPE_KIND_COMPLEX &&
                    !zero_cc_type_is_complex(ipt)) {
                    /* Complex arg, scalar param (inlined): convert the
                     * address-form object, not its address. */
                    a_temp = zc_complex_to_scalar(c, a_temp, ca_ti, p_is_fp,
                        ipt->tag == TYPE_BOOL, ipt->size, zero_cc_type_is_unsigned(ipt));
                } else if (a_dec_w && !p_dec_w) {
                    /* Decimal argument, non-decimal param (inlined): convert the BID value to the param's
                     * value form, like the real call path. */
                    a_temp = zc_dec_to_value_zt(c, a_temp, a_dec_w, ipt);
                } else if (p_dec_w) {
                    /* Decimal param (inlined): the body reads
                     * the width's value form; convert like the real call path. */
                    a_temp = zc_dec_from_value(c, a_temp, a_dec_ti, p_dec_w);
                } else if (a_is_f128) {
                    /* Quad argument, non-quad param (inlined):
                     * convert the address-form object to the param's value form, like the real call
                     * path; the scalar chain below would cvtsi2sd/cvttsd2si the address. */
                    a_temp = zc_f128_convert_from_zt(c, a_temp, ipt);
                } else if (ipt->is_half && ipt->size == 2) {
                    /* _Float16 param: body reads the binary16 bits. */
                    if (!c->expr.is_float) {
                        int hf = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)hf, (uint32_t)a_temp);
                        a_temp = hf;
                    }
                    int hb = zc_alloc_temp(c);
                    zc_emit_cvtd2h(c, (uint32_t)hb, (uint32_t)a_temp);
                    a_temp = hb;
                    c->expr.is_float = 0;
                } else if (ipt->is_bf16 && ipt->size == 2) {
                    /* __bf16 param: body reads the bfloat16 bits. */
                    if (!c->expr.is_float) {
                        int hf = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)hf, (uint32_t)a_temp);
                        a_temp = hf;
                    }
                    int hb = zc_alloc_temp(c);
                    zc_emit_cvtd2bf(c, (uint32_t)hb, (uint32_t)a_temp);
                    a_temp = hb;
                    c->expr.is_float = 0;
                } else if (zc_zt_is_quad(c, ipt)) {
                    /* __float128 param: body reads 16B object address. */
                    ZeroCCASTNode *qan = zero_cc_ast_get(arena, a_ref);
                    TypeInfo *qti = qan ? ast_node_get_typeinfo(c, qan) : NULL;
                    a_temp = zc_f128_convert_temp(c, a_temp, qti);
                    c->expr.is_float = 0;
                } else
                if (!c->expr.is_float) {
                    if (p_is_fp) {
                        a_temp = zc_emit_int_to_double_node(c, arena, a_ref, a_temp, ipt->tag == TYPE_FLOAT);
                    } else if (p_is128 && !a_is128) {
                        int t128 = zc_alloc_temp(c);
                        bool src_signed = false;
                        ZeroCCASTNode *an0 = zero_cc_ast_get(arena, a_ref);
                        TypeInfo *ati = an0 ? ast_node_get_typeinfo(c, an0) : NULL;
                        if (ati) {
                            int k = ati->kind;
                            src_signed = (k == TYPE_KIND_CHAR || k == TYPE_KIND_SHORT ||
                                          k == TYPE_KIND_INT || k == TYPE_KIND_LONG) &&
                                         !(ati->modifiers & TYPE_MOD_UNSIGNED);
                        }
                        if (zc_target_is_32bit(c)) a_temp = zc_w32_i128_from_scalar(c, a_temp, c->expr.is_64 != 0, !src_signed);
                        else { if (src_signed) ir_emit_sext64_128(c, t128, a_temp); else ir_emit_zext64_128(c, t128, a_temp); a_temp = t128; }
                        a_is128 = true;
                    } else if (!p_is128 && a_is128) {
                        int t64 = zc_alloc_temp(c);
                        t64 = zc_target_is_32bit(c) ? zc_w32_i128_trunc64(c, a_temp) : t64;
                        if (!zc_target_is_32bit(c)) ir_emit_trunc128_64(c, t64, a_temp);
                        a_temp = t64;
                        a_is128 = false;
                    }
                    /* Extend integer argument if narrow */
                    if (!a_is128 && !p_is_fp) {
                        zero_cc_emit_int_extend(c, a_temp, ipt);
                    }
                } else if (!p_is_fp) {
                    if (p_is128) { a_temp = zc_emit_fp_to_i128(c, a_temp, ipt && ipt->tag == TYPE_UINT128); a_is128 = true; }
                    else if (ipt && ipt->tag == TYPE_BOOL) a_temp = lower_bool_from_double(c, a_temp);
                    else a_temp = zc_emit_fp_to_int(c, a_temp, ipt->size, zero_cc_type_is_unsigned(ipt));
                    zero_cc_emit_int_extend(c, a_temp, ipt);
                }
                /* The body reads a 64-bit param as a register pair: widen a
                 * narrower argument, like the real call path. */
                if (zc_target_is_32bit(c) && !c->expr.is_64 && zc_scalar_i64_pair(c, ipt)) {
                    int wide = zc_alloc_temp(c);
                    if (ca_ti && type_is_integer(ca_ti) && !type_is_unsigned(ca_ti))
                        ir_emit_sext32_64(c, wide, a_temp);
                    else
                        ir_emit_zext32_64(c, wide, a_temp);
                    a_temp = wide;
                }
                c->expr.is_64 = 0;
                /* Quad/decimal32/128 params are addresses/GPR bits; _Decimal64 is FP. */
                inlined_param_is_float[p_idx] = ((zc_zt_is_quad(c, ipt)) || (p_dec_w && p_dec_w != 64)) ? false : p_is_fp;
                inlined_param_temps[p_idx++] = a_temp;
                ZeroCCASTNode *an = zero_cc_ast_get(arena, a_ref);
                a_ref = an ? an->next : AST_NULL;
            }
            int va_pack_len = 0;
            if (callee_fn->is_variadic) {
                ASTRef vp = a_ref;
                while (vp != AST_NULL) {
                    va_pack_len++;
                    ZeroCCASTNode *vpn = zero_cc_ast_get(arena, vp);
                    vp = vpn ? vpn->next : AST_NULL;
                }
            }

            /* 2. Clone callee body AST into caller's current arena */
            ASTRef cloned_body = zero_cc_ast_clone(callee_arena, (ASTRef)callee_fn->inline_body, arena);
            if (cloned_body != AST_NULL && callee_fn->is_variadic) {
                zc_ast_splice_va_arg_pack(arena, cloned_body, a_ref, va_pack_len, 0);
            }
            if (cloned_body != AST_NULL) {
                int inline_res_temp = zc_alloc_temp(c);
                uint16_t inline_exit_label = c->ir.next_label++;

                /* Save previous inlining context */
                int prev_bound = c->loc.lookup_bound;
                int prev_depth = c->lowering.inlining.active_depth;
                void *prev_perm_arena = c->lowering.inlining.perm_arena;
                int prev_ret_temp = c->lowering.inlining.return_target_temp;
                uint16_t prev_ret_label = c->lowering.inlining.return_target_label;
                ZeroCCType prev_ret_type = c->lowering.inlining.return_type;
                bool prev_ret_variadic = c->lowering.inlining.return_is_variadic;
                int prev_param_count = c->lowering.inlining.param_count;
                const char *prev_param_names[8];
                int prev_param_temps[8];
                bool prev_param_is_func_ptr[8];
                bool prev_param_is_128[8];
                bool prev_param_is_64[8];
                bool prev_param_is_const[8];
                int64_t prev_param_const_val[8];
                const char *prev_param_fn_target[8];
                bool prev_param_is_float[8];
                for (int p = 0; p < 8; p++) {
                    prev_param_names[p] = c->lowering.inlining.param_names[p];
                    prev_param_temps[p] = c->lowering.inlining.param_temps[p];
                    prev_param_is_func_ptr[p] = c->lowering.inlining.param_is_func_ptr[p];
                    prev_param_is_128[p] = c->lowering.inlining.param_is_128[p];
                    prev_param_is_64[p] = c->lowering.inlining.param_is_64[p];
                    prev_param_is_const[p] = c->lowering.inlining.param_is_const[p];
                    prev_param_const_val[p] = c->lowering.inlining.param_const_val[p];
                    prev_param_fn_target[p] = c->lowering.inlining.param_fn_target[p];
                    prev_param_is_float[p] = c->lowering.inlining.param_is_float[p];
                }

                /* Setup new inlining context */
                c->loc.lookup_bound = 0;
                c->lowering.inlining.active_depth = prev_depth + 1;
                c->lowering.inlining.inline_count++;
                c->lowering.inlining.perm_arena = callee_fn->perm_arena ? callee_fn->perm_arena : c->lto_perm_arena;
                c->lowering.inlining.return_target_temp = inline_res_temp;
                c->lowering.inlining.return_target_label = inline_exit_label;
                c->lowering.inlining.return_type = callee_fn->return_type;
                c->lowering.inlining.return_is_variadic = callee_fn->is_variadic;
                c->lowering.inlining.param_count = (int)callee_fn->param_count;
                for (int p = 0; p < (int)callee_fn->param_count && p < 8; p++) {
                    c->lowering.inlining.param_names[p] = callee_fn->param_names[p];
                    c->lowering.inlining.param_temps[p] = inlined_param_temps[p];
                    c->lowering.inlining.param_is_func_ptr[p] =
                        (callee_fn->param_types &&
                         (callee_fn->param_types[p].is_func_ptr ||
                          callee_fn->param_types[p].tag == TYPE_PTR));
                    c->lowering.inlining.param_is_128[p] =
                        (callee_fn->param_types &&
                         (callee_fn->param_types[p].tag == TYPE_INT128 ||
                          callee_fn->param_types[p].tag == TYPE_UINT128));
                    c->lowering.inlining.param_is_64[p] =
                        (zc_target_is_32bit(c) && callee_fn->param_types &&
                         (callee_fn->param_types[p].tag == TYPE_INT64 ||
                          callee_fn->param_types[p].tag == TYPE_UINT64));
                    c->lowering.inlining.param_is_const[p] = inlined_param_is_const[p];
                    c->lowering.inlining.param_const_val[p] = inlined_param_const_val[p];
                    c->lowering.inlining.param_fn_target[p] = inlined_param_fn_target[p];
                    c->lowering.inlining.param_is_float[p] = inlined_param_is_float[p];
                }

                /* Lower inlined body statements into IR */
                lower_node(c, arena, cloned_body);

                /* `inline_res_temp` must be DEFINED on every path
                 * reaching the exit label - the caller may read it for any call expression (a ternary arm,
                 * `x ? f() : g()`, MOVs the arm's "value" into the
                 * result temp even for void arms).  The non-inlined
                 * path always emits `MOV res = VREG_0` after the CALL, so do the same here: the fallthrough
                 * materializes VREG_0 (a body that falls off the end
                 * without a return - noreturn body or missing return,
                 * both UB but accepted - otherwise leaves the temp
                 * undefined: c-torture compile/pr37913), and an
                 * inlined `return;` in a void body is patched the same way in lower_stmt_return (c-torture
                 * compile/pr39394: `x ? f1() : f1()` with an empty
                 * inline body).  Unspecified value, matching the
                 * non-inlined case; dead code when every path returns a value. */
                if ((callee_fn->return_type.tag == TYPE_FLOAT ||
                     callee_fn->return_type.tag == TYPE_DOUBLE) &&
                    !(zc_zt_is_quad(c, &callee_fn->return_type)) &&
                    !(callee_fn->return_type.is_decimal && zc_dec_active(c) &&
                      zc_dec_width_zt(&callee_fn->return_type) != 64)) {
                    ir_emit_fmov(c, (uint32_t)inline_res_temp, (uint32_t)VREG_F0);
                } else {
                    ir_emit_mov_reg(c, inline_res_temp, VREG_0);
                }
                ir_emit_label(c, inline_exit_label);

                /* Restore previous inlining context */
                c->loc.lookup_bound = prev_bound;
                c->lowering.inlining.active_depth = prev_depth;
                c->lowering.inlining.perm_arena = prev_perm_arena;
                c->lowering.inlining.return_target_temp = prev_ret_temp;
                c->lowering.inlining.return_target_label = prev_ret_label;
                c->lowering.inlining.return_type = prev_ret_type;
                c->lowering.inlining.return_is_variadic = prev_ret_variadic;
                c->lowering.inlining.param_count = prev_param_count;
                for (int p = 0; p < 8; p++) {
                    c->lowering.inlining.param_names[p] = prev_param_names[p];
                    c->lowering.inlining.param_temps[p] = prev_param_temps[p];
                    c->lowering.inlining.param_is_func_ptr[p] = prev_param_is_func_ptr[p];
                    c->lowering.inlining.param_is_128[p] = prev_param_is_128[p];
                    c->lowering.inlining.param_is_64[p] = prev_param_is_64[p];
                    c->lowering.inlining.param_is_const[p] = prev_param_is_const[p];
                    c->lowering.inlining.param_const_val[p] = prev_param_const_val[p];
                    c->lowering.inlining.param_fn_target[p] = prev_param_fn_target[p];
                    c->lowering.inlining.param_is_float[p] = prev_param_is_float[p];
                }

                c->expr.is_float = (callee_fn->return_type.tag == TYPE_FLOAT ||
                                         callee_fn->return_type.tag == TYPE_DOUBLE) &&
                                        !(zc_zt_is_quad(c, &callee_fn->return_type)) &&
                                        !(callee_fn->return_type.is_decimal && zc_dec_active(c) &&
                                          zc_dec_width_zt(&callee_fn->return_type) != 64);
                /* Sprint 110: an inlined 128-bit return yields a GPR128 temp - tell the caller its value
                 * is 128-bit so consuming ops (binops, assigns, casts) classify it correctly. */
                c->expr.is_128 = (callee_fn->return_type.tag == TYPE_INT128 ||
                                       callee_fn->return_type.tag == TYPE_UINT128) ? 1 : 0;
                c->expr.is_64 = (zc_target_is_32bit(c) &&
                                      (callee_fn->return_type.tag == TYPE_INT64 ||
                                       callee_fn->return_type.tag == TYPE_UINT64)) ? 1 : 0;
                *out_temp = inline_res_temp;
                return true;
            }
        }
    }
    return false;
}
/* Sprint 398: Inter-procedural constant propagation and function cloning at a
 * call site (details in the comment below).  Retargets *callee_fn_io and *name_io
 * to a matching clone when one is created or found; otherwise leaves them. */
static void lower_call_specialize(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
                                  ZeroCCFunction **callee_fn_io, const char **name_io) {
    ZeroCCFunction *callee_fn = *callee_fn_io;
    const char *name = *name_io;
    /* Sprint 217 & Sprint 267: Inter-Procedural Constant Propagation & Function Cloning:
     * If callee has a saved AST body (lto_body), is not variadic, and has
     * compile-time constant scalar arguments, specialize into a dedicated clone.
     * Extended in Sprint 267 to support:
     *   - Static functions and non-static global functions under -flto
     *   - Cross-TU functions under -flto (cloned in owning callee TU) */
    bool can_specialize = callee_fn && zc_func_binds_locally(c, callee_fn) && (callee_fn->is_static || c->lto_mode) &&
                          callee_fn->lto_body != AST_NULL &&
                          !callee_fn->is_variadic && !callee_fn->is_clone &&
                          (c->opts.opt_level >= OPT_LEVEL_O2 || c->lto_mode) &&
                          c->lowering.inlining.active_depth == 0 && callee_fn->param_count <= 8;
    if (can_specialize) {
        bool has_const = false;
        bool p_is_c[8] = {false};
        int64_t p_val[8] = {0};
        size_t p_i = 0;
        ASTRef a_cur = node->right;
        while (a_cur != AST_NULL && p_i < callee_fn->param_count && p_i < 8) {
            const ZeroCCType *ipt = &callee_fn->param_types[p_i];
            int64_t cv = 0;
            /* A param that the body writes to or takes the address of is not a constant: specializing it
             * would freeze every read at the call-site value (`while (n > 0) n -= 1;` never terminates). */
            bool p_written = false;
            if (callee_fn->param_names && callee_fn->param_names[p_i] && callee_fn->ast_arena) {
                const char *pn = callee_fn->param_names[p_i];
                ZeroCCASTArena *ca = (ZeroCCASTArena *)callee_fn->ast_arena;
                p_written = zero_cc_ast_assigns_to_param(ca, (ASTRef)callee_fn->lto_body, &pn, 1) ||
                            zero_cc_ast_addr_of_param(ca, (ASTRef)callee_fn->lto_body, &pn, 1);
            }
            if (!p_written && zc_lto_is_scalar_int_type(c, ipt) && zc_ast_const_eval(c, arena, a_cur, &cv)) {
                switch (ipt->tag) {
                    case TYPE_BOOL:   cv = cv ? 1 : 0; break;
                    case TYPE_INT8:   cv = (int64_t)(int8_t)cv; break;
                    case TYPE_UINT8:  cv = (int64_t)(uint8_t)cv; break;
                    case TYPE_INT16:  cv = (int64_t)(int16_t)cv; break;
                    case TYPE_UINT16: cv = (int64_t)(uint16_t)cv; break;
                    case TYPE_INT32:
                    case TYPE_ENUM:   cv = (int64_t)(int32_t)cv; break;
                    case TYPE_UINT32: cv = (int64_t)(uint32_t)cv; break;
                    default: break;
                }
                p_is_c[p_i] = true;
                p_val[p_i] = cv;
                has_const = true;
            }
            ZeroCCASTNode *an = zero_cc_ast_get(arena, a_cur);
            a_cur = an ? an->next : AST_NULL;
            p_i++;
        }
        if (has_const && !zc_has_vla_row_param(callee_fn) && !callee_fn->has_static_label_addr) {
            ZeroCCCompiler *callee_tu = c;
            if (c->lto_mode && c->lto_ctx) {
                ZeroCCLTOContext *lto_ctx = (ZeroCCLTOContext *)c->lto_ctx;
                if (callee_fn->owner_tu >= 0 && callee_fn->owner_tu < lto_ctx->tu_count &&
                    lto_ctx->tus[callee_fn->owner_tu]) {
                    callee_tu = lto_ctx->tus[callee_fn->owner_tu];
                }
            }

            /* Look for existing matching clone in callee_tu */
            ZeroCCFunction *match_clone = NULL;
            size_t orig_fn_idx = (size_t)(callee_fn - callee_tu->syms.functions);
            size_t clone_count_for_orig = 0;
            for (size_t fi = 0; fi < callee_tu->syms.function_count; fi++) {
                ZeroCCFunction *f = &callee_tu->syms.functions[fi];
                if (f->is_clone && f->clone_orig_fn_idx == orig_fn_idx) {
                    clone_count_for_orig++;
                    bool same = true;
                    for (size_t p = 0; p < callee_fn->param_count && p < 8; p++) {
                        if (f->lto_param_is_const[p] != p_is_c[p]) { same = false; break; }
                        if (p_is_c[p] && f->lto_param_const_val[p] != p_val[p]) { same = false; break; }
                    }
                    if (same) {
                        match_clone = f;
                        break;
                    }
                }
            }
            if (!match_clone && clone_count_for_orig < 8 && callee_tu->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
                ZeroCCFunction *clone = &callee_tu->syms.functions[callee_tu->syms.function_count++];
                memcpy(clone, callee_fn, sizeof(ZeroCCFunction));
                clone->is_clone = true;
                clone->clone_orig_fn_idx = orig_fn_idx;
                clone->owner_tu = callee_tu->tu_index;
                clone->is_static = (callee_tu == c && callee_fn->is_static);
                clone->text_offset = 0;
                clone->text_size = 0;
                clone->lto_defer = (c->lto_mode && callee_tu->lto_phase == 2) ? true : false;
                clone->lto_lowered = false;
                clone->can_inline = false;
                clone->dwarf_vars = NULL;
                clone->dwarf_var_count = 0;
                clone->call_count = 0;
                clone->asm_name[0] = '\0';
                clone->param_dim_arena = NULL;
                if (callee_fn->lto_local_count > 0 && callee_fn->lto_locals) {
                    clone->lto_locals = (ZeroCCSym *)malloc(callee_fn->lto_local_count * sizeof(ZeroCCSym));
                    if (clone->lto_locals) {
                        memcpy(clone->lto_locals, callee_fn->lto_locals, callee_fn->lto_local_count * sizeof(ZeroCCSym));
                        clone->lto_local_count = callee_fn->lto_local_count;
                    } else {
                        clone->lto_local_count = 0;
                    }
                } else {
                    clone->lto_locals = NULL;
                    clone->lto_local_count = 0;
                }
                char suffix[64] = {0};
                for (size_t p = 0; p < callee_fn->param_count && p < 8; p++) {
                    clone->lto_param_is_const[p] = p_is_c[p];
                    clone->lto_param_const_val[p] = p_val[p];
                    if (p_is_c[p]) {
                        char part[32];
                        if (p_val[p] < 0) {
                            uint64_t mag = (uint64_t)0 - (uint64_t)p_val[p];
                            snprintf(part, sizeof(part), "_p%zu_n%llu", p, (unsigned long long)mag);
                        } else {
                            snprintf(part, sizeof(part), "_p%zu_%llu", p, (unsigned long long)p_val[p]);
                        }
                        strncat(suffix, part, sizeof(suffix) - strlen(suffix) - 1);
                    }
                }
                snprintf(clone->name, sizeof(clone->name), "%.60s.const%.60s", callee_fn->name, suffix);
                callee_fn->has_specialized_clones = true;
                match_clone = clone;
            }
            if (match_clone) {
                callee_fn = match_clone;
                name = match_clone->name;
                if (callee_tu != c && !zero_cc_find_function(c, match_clone->name)) {
                    if (c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
                        ZeroCCFunction *ext_fn = &c->syms.functions[c->syms.function_count++];
                        memset(ext_fn, 0, sizeof(*ext_fn));
                        snprintf(ext_fn->name, sizeof(ext_fn->name), "%s", match_clone->name);
                        ext_fn->owner_tu = c->tu_index;
                        ext_fn->is_prototype = true;
                        ext_fn->has_prototype = true;
                        ext_fn->is_external = true;
                        ext_fn->return_type = match_clone->return_type;
                        ext_fn->returns_struct = match_clone->returns_struct;
                        ext_fn->ret_struct_sz = match_clone->ret_struct_sz;
                        ext_fn->param_count = match_clone->param_count;
                        ext_fn->param_types = match_clone->param_types;
                    }
                }
            }
        }
    }
    *callee_fn_io = callee_fn;
    *name_io = name;
}

/* Sprint 400: 9-16 byte struct return: SSE-class pairs are materialized into a stack object and returned by address, integer pairs stay in the register pair. Stores the result temp in *out_temp and returns true when it applies. */
/* A record type rebuilt from TypeInfo has no member list, which the AArch32
 * and RISC-V return classifiers read. Restore it from the declared record. */
static void zc_restore_record_members(ZeroCCCompiler *c, ZeroCCType *t) {
    if ((c->tgt.isa != ISA_AARCH32 && c->tgt.isa != ISA_RISCV32 && c->tgt.isa != ISA_RISCV64) ||
        (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) || t->members || !t->struct_name[0]) return;
    const ZeroCCType *record = zero_cc_find_struct(c, t->struct_name);
    if (record && record->tag == t->tag && record->size == t->size) *t = *record;
}

static bool lower_call_small_struct_ret(ZeroCCCompiler *c, ZeroCCASTNode *node, ZeroCCType call_ret_type, size_t call_ir_idx, bool callee_uses_sret, bool callee_is_variadic, int *out_temp) {
    /* Sprint 527: struct { long double x; } returns in x87 ST0. */
    if (!callee_uses_sret && c->tgt.isa == ISA_X86_64 && !c->is_win64_abi &&
        zc_abi_struct_x87_return(&call_ret_type)) {
        if (c->opts.ext80_long_double) {
            *out_temp = zc_ext80_from_st0(c);
            return true;
        }
        c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 32;
        int32_t res_off = c->loc.stack_frame;
        zc_x87_ld_from_st0(c, -(res_off - 16), -res_off);
        int z8 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, z8, 0);
        ir_emit_store(c, z8, BE(c)->fp_reg, -res_off + 8);
        int addr = zc_alloc_temp(c);
        ir_emit_lea(c, addr, BE(c)->fp_reg, -res_off);
        *out_temp = addr;
        return true;
    }
    if (!callee_uses_sret && ((!callee_is_variadic && zc_a32_hfa_materialize(c, &call_ret_type, out_temp)) ||
        zc_rv32_fp_pair_materialize(c, &call_ret_type, out_temp))) return true; /* 830/1022 */
    /* Check if function returns a 9-16 byte struct/union */
    if (!callee_uses_sret && (call_ret_type.tag == TYPE_STRUCT || call_ret_type.tag == TYPE_UNION) &&
        call_ret_type.size > 8 && call_ret_type.size <= 16 &&
        !zc_abi_vector_class(c, &call_ret_type)) {
        TypeInfo *ret_unit_ti = ast_node_get_typeinfo(c, node);
        ZcSysvUnits units = zc_sysv_record_units_ti(c, ret_unit_ti);
        bool u0fp = units.fp[0], u1fp = units.fp[1];
        if (units.sse) {
            /* Sprint 158 (x86-64): an SSE/SSEup 9-16B struct return arrives in the class register pair -
             * SSE class (both units FP): XMM0+XMM1; SSEup: the single FP unit in XMM0 and the integral
             * unit in RAX (System V: the integer half of a return is always RAX). Materialize into a stack
             * object and hand back its ADDRESS (address form, like the >16B sret buffer -
             * zc_record_expr_is_addr recognizes the class) so every consumer (assign/arg/return/member)
             * copies from memory. The pre-158 all-GPR-pair model broke gcc interop (test/abi_interop
             * s03_struct16). */
            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
            c->loc.stack_frame += (int32_t)((call_ret_type.size + 7) & ~(size_t)7);
            int32_t res_off = c->loc.stack_frame;
            int addr = zc_alloc_temp(c);
            ir_emit_lea(c, addr, BE(c)->fp_reg, -res_off);
            if (u0fp) {
                ir_emit_vstoresd(c, (uint32_t)addr, (uint32_t)VREG_F0);
            } else {
                int t0 = zc_alloc_temp(c);
                ir_emit_mov_reg(c, t0, VREG_0);
                ir_emit_store(c, t0, BE(c)->fp_reg, -res_off);
            }
            if (call_ret_type.size > 8) {
                int a2 = zc_alloc_temp(c);
                ir_emit_lea(c, a2, BE(c)->fp_reg, -res_off + 8);
                if (u1fp) {
                    /* SSE class: second unit in XMM1; SSEup: the FP unit (whatever position) in XMM0. */
                    ir_emit_vstoresd(c, (uint32_t)a2, (uint32_t)(u0fp ? VREG_F1 : VREG_F0));
                } else {
                    /* SSEup return: the integral unit arrives in RAX (VREG_0) - System V return rule. */
                    int t1 = zc_alloc_temp(c);
                    ir_emit_mov_reg(c, t1, VREG_0);
                    size_t rem = call_ret_type.size - 8;
                    if (rem >= 8) {
                        ir_emit_store(c, t1, BE(c)->fp_reg, -res_off + 8);
                    } else {
                        int da = zc_alloc_temp(c);
                        ir_emit_lea(c, da, BE(c)->fp_reg, -res_off + 8);
                        zc_store_low_bytes(c, t1, da, rem);
                    }
                }
            }
            *out_temp = addr;
            return true;
        }
        /* Store struct return info in label_idx: high byte = 1, low byte = size */
        if (call_ir_idx < ir_get_count(c)) {
            Instr *last_instr = (Instr*)&ir_get_buffer(c)[call_ir_idx];
            last_instr->call_ret_size = (uint8_t)(call_ret_type.size & 0xFF);
        }
        /* 9-16 byte struct return uses integer register pair */
        *out_temp = VREG_0;
        return true;
    }
    return false;
}

/* Sprint 400: vector return: materialize into an aligned stack temp and hand back its address. Stores the result temp in *out_temp and returns true when it applies. */
static bool lower_call_vector_ret(ZeroCCCompiler *c, ZeroCCType call_ret_type, size_t call_ir_idx,
                                  bool callee_uses_sret, bool callee_is_ms_abi, ZcShortVectorLayout layout,
                                  bool ret_variadic,
                                  int *out_temp) {
    bool a32_vec128 = !callee_uses_sret && layout.lane == ZC_SHORT_VEC_A32_D0_D1_RETURN;
    if (a32_vec128 && !layout.core_result) {
        *out_temp = zc_a32_hfa_store_lanes(c, &call_ret_type, layout.lane_bytes, layout.lanes);
        return true;
    }
    if (!callee_uses_sret && (callee_is_ms_abi ? zero_cc_type_is_vector(&call_ret_type) : zc_abi_vector_class(c, &call_ret_type)) &&
        ((call_ret_type.size >= 1 && call_ret_type.size <= 16) ||
         zero_cc_abi_vec256_in_ymm(c, &call_ret_type, callee_is_ms_abi) ||
         zero_cc_abi_vec512_in_zmm(c, &call_ret_type, callee_is_ms_abi))) {
        size_t vsz = call_ret_type.size;
        if (a32_vec128 && c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
            c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
        if (vsz > 16) c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
        c->loc.stack_frame = (c->loc.stack_frame + (int32_t)vsz + 7) & ~7;
        int32_t res_off = c->loc.stack_frame;
        if (vsz == 32) {
            /* SysV x86-64 + AVX: returned whole in YMM0 */
            c->loc.stack_frame = (c->loc.stack_frame + 31) & ~31;
            res_off = c->loc.stack_frame;
            int va = zc_alloc_temp(c);
            ir_emit_lea(c, va, BE(c)->fp_reg, -res_off);
            ir_emit(c, (Instr){.op = OP_V256_STORE, .temp_dest = TEMP_NONE,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)VREG_F0,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            *out_temp = va;
            return true;
        }
        if (vsz == 64) {
            /* SysV x86-64 + AVX-512F: returned whole in ZMM0 */
            c->loc.stack_frame = (c->loc.stack_frame + 63) & ~63;
            res_off = c->loc.stack_frame;
            int va = zc_alloc_temp(c);
            ir_emit_lea(c, va, BE(c)->fp_reg, -res_off);
            ir_emit(c, (Instr){.op = OP_V512_STORE, .temp_dest = TEMP_NONE,
                               .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)VREG_F0,
                               .flags_out = 0xFF, .flags_in = 0xFF});
            *out_temp = va;
            return true;
        }
        if (vsz == 16 && (callee_is_ms_abi ||
            zc_target_traits(c)->pass_large_struct_by_value_on_stack || layout.lane == ZC_SHORT_VEC_A64_Q)) {
            /* SysV or Win64 XMM0, or AAPCS64 q0, holds the complete vector. */
            c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
            res_off = c->loc.stack_frame;
            int va = zc_alloc_temp(c);
            ir_emit_lea(c, va, BE(c)->fp_reg, -res_off);
            ir_emit_vstore(c, (uint32_t)va, (uint32_t)VREG_F0);
            *out_temp = va;
            return true;
        }
        if (vsz == 8 && zc_target_is_32bit(c))
            zc_ilp32_vec8_ret_store(c, ret_variadic, res_off, call_ir_idx);
        else if (a32_vec128) {
            /* Save all result words before materializing the address temp. */
            for (unsigned i = 0; i < layout.lanes; i++)
                ir_emit_store(c, zc_a32_vec128_core_result_reg(i), BE(c)->fp_reg, -res_off + (int)(i * layout.lane_bytes));
        } else if (vsz > 8) {
            if (call_ir_idx < ir_get_count(c)) {
                Instr *li = (Instr*)&ir_get_buffer(c)[call_ir_idx];
                li->call_ret_size = (uint8_t)(call_ret_type.size & 0xFF);
            }
            int t0 = zc_alloc_temp(c);
            ir_emit_mov_reg(c, t0, VREG_0);
            ir_emit_store(c, t0, BE(c)->fp_reg, -res_off);
            int t1 = zc_alloc_temp(c);
            ir_emit_mov_reg(c, t1, VREG_2);
            ir_emit_store(c, t1, BE(c)->fp_reg, -res_off + 8);
        } else {
            int t0 = zc_alloc_temp(c);
            ir_emit_mov_reg(c, t0, VREG_0);
            int a0 = zc_alloc_temp(c);
            ir_emit_lea(c, a0, BE(c)->fp_reg, -res_off);
            if (vsz == 1) ir_emit_store_byte(c, t0, a0);
            else if (vsz == 2) ir_emit_store_16(c, t0, a0);
            else if (vsz == 4) ir_emit_store_32(c, t0, a0);
            else ir_emit_store_64(c, t0, a0);
        }
        int addr = zc_alloc_temp(c);
        ir_emit_lea(c, addr, BE(c)->fp_reg, -res_off);
        *out_temp = addr;
        return true;
    }
    return false;
}

/* Sprint 401: GNU variably-modified struct argument: two GPR units (address, runtime size). Returns true when the argument was handled and the loop advances. */
static bool lower_call_arg_vla_struct(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef arg, ZeroCCASTNode *arg_node, int gp_regs_avail, int *gp_stream, int *int_arg_idx, int32_t *int_spill_offsets, uint8_t *int_spill_stack_pos, int *stack_arg_count, int temp) {
    const ZeroCCType *arg_vla = NULL;
    if (arg_node && arg_node->tag == NODE_IDENT) {
        ZeroCCSym *as = zero_cc_find_local(c, arg_node->s.str);
        if (as) arg_vla = zc_find_vla_struct(&as->type);
        else {
            ZeroCCGlobalVar *agv = find_global_var(c, arg_node->s.str);
            if (agv) arg_vla = zc_find_vla_struct(&agv->type);
        }
    } else if (arg_node) {
        TypeInfo *ati = ast_node_get_typeinfo(c, arg_node);
        if (ati && (ati->kind == TYPE_KIND_STRUCT || ati->kind == TYPE_KIND_UNION) &&
            ati->details.record.is_vla_struct && ati->details.record.tag) {
            ZeroCCType *reg = zero_cc_find_struct(c, ati->details.record.tag);
            if (reg) arg_vla = zc_find_vla_struct(reg);
        }
    }
    if (arg_vla) {
        if (!arg_vla->members && arg_vla->struct_name[0]) {
            ZeroCCType *reg = zero_cc_find_struct(c, arg_vla->struct_name);
            if (reg) arg_vla = reg;
        }
        int obj_addr = zero_cc_lower_lvalue_addr(c, arena, arg);
        if (obj_addr == TEMP_NONE) obj_addr = temp;
        ASTRef sz_ast = zc_vla_struct_size_ast(arena, (ZeroCCASTArena *)c->tu_ast_arena, arg_vla, arg_vla->struct_name);
        int size_t2 = (sz_ast != AST_NULL) ? lower_expr(c, arena, sz_ast) : (int)TEMP_NONE;
        if (size_t2 == TEMP_NONE) {
            size_t2 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, size_t2, (int32_t)arg_vla->size);
        }
        for (int unit = 0; unit < 2; unit++) {
            int val = (unit == 0) ? obj_addr : size_t2;
            int_spill_stack_pos[(*int_arg_idx)] = ((*gp_stream) < gp_regs_avail) ? 255 : (uint8_t)((*stack_arg_count)++);
            (*gp_stream)++;
            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
            c->loc.stack_frame += 8;
            int32_t slot = c->loc.stack_frame;
            ir_emit_store(c, val, BE(c)->fp_reg, -slot);
            if ((*int_arg_idx) < IR_CALL_MAX_ARGS) {
                int_spill_offsets[(*int_arg_idx)] = slot;
                (*int_arg_idx)++;
            }
        }
        return true;
    }
    return false;
}

/* Sprint 401: C99 complex argument: loads the real and imaginary halves and spills them to the FP or GPR argument streams. Returns true when the argument was handled and the loop advances. */
static bool lower_call_arg_complex(ZeroCCCompiler *c, ZeroCCASTNode *arg_node, ZeroCCFunction **callee_fn,
        int *fp_arg_idx, int fp_regs_avail, int32_t *fp_spill_offsets, uint8_t *fp_spill_stack_pos,
        int *fp_stream, int gp_regs_avail, int *gp_stream, int *int_arg_idx, int32_t *int_spill_offsets,
        uint8_t *int_spill_stack_pos, int param_idx, bool is_var_arg, bool variadic, int *stack_arg_count, int *temp,
        bool x87_ext, const ZeroCCType *a32_named_cx_double) {
    /* Sprint 813: anonymous variadic args have no declared parameter type
     * (promotions keep them complex); nested param_types lead with captures. */
    int pti = param_idx - 1;
    if ((*callee_fn) && (*callee_fn)->is_nested)
        pti += (int)(*callee_fn)->nested_captured_count + 2 * (*callee_fn)->goto_pair_count;
    const ZeroCCType *cx_formal = a32_named_cx_double ? a32_named_cx_double :
        (!is_var_arg && (*callee_fn) && (*callee_fn)->param_types && pti >= 0 && pti < (int)(*callee_fn)->param_count
            ? &(*callee_fn)->param_types[pti] : NULL);
    bool param_is_cx = cx_formal && zero_cc_type_is_complex(cx_formal);
    ZeroCCASTNode *cx_an = arg_node;
    TypeInfo *cx_ati = cx_an ? ast_node_get_typeinfo(c, cx_an) : NULL;
    bool arg_is_cx = (cx_ati && cx_ati->kind == TYPE_KIND_COMPLEX);
    if (!arg_is_cx && arg_node && arg_node->tag == NODE_IDENT) {
        ZeroCCSym *as = zero_cc_find_local(c, arg_node->s.str);
        if (as && zero_cc_type_is_complex(&as->type)) arg_is_cx = true;
        else {
            ZeroCCGlobalVar *ag = find_global_var(c, arg_node->s.str);
            if (ag && zero_cc_type_is_complex(&ag->type)) arg_is_cx = true;
        }
    }
    /* Real-part extraction (C99 6.3.1.7) applies only when the declaration actually names a non-complex
     * parameter at this position - a no-prototype / old-style decl (`void f();`) says nothing about the
     * parameter, and default argument promotions keep _Complex T complex, so the complex value must be
     * marshalled as complex (c-torture execute/20010605-2). */
    bool param_declared = cx_formal != NULL;
    if (param_declared && !param_is_cx && arg_is_cx) {
        /* C99 6.3.1.7: complex to scalar parameter conversion. */
        const ZeroCCType *pt_cx = cx_formal;
        (*temp) = zc_complex_to_scalar(c, *temp, cx_ati,
            pt_cx->tag == TYPE_FLOAT || pt_cx->tag == TYPE_DOUBLE,
            pt_cx->tag == TYPE_BOOL, pt_cx->size, zero_cc_type_is_unsigned(pt_cx));
    } else if (param_is_cx || arg_is_cx) {
        const ZeroCCType *formal_elem = param_is_cx ? cx_formal->base : NULL;
        const TypeInfo *actual_elem = cx_ati && cx_ati->kind == TYPE_KIND_COMPLEX ? cx_ati->details.array.base : NULL;
        ZcComplexLayout layout = zc_complex_call_layout(c, formal_elem, actual_elem);
        size_t cesz = layout.part_bytes, csz = layout.object_bytes;
        size_t read_esz = arg_is_cx && actual_elem ? type_size(actual_elem) :
                          zc_complex_call_part(formal_elem, actual_elem);
        int arg_half = zc_cx_elem_half_ti(actual_elem);
        bool cx_nested = (*callee_fn) && (*callee_fn)->is_nested;
        /* The RV64 native variadic cursor sees only GP words, including
         * for nested calls. Named complex parameters retain their route. */
        bool legacy_nested = cx_nested && !(c->tgt.isa == ISA_RISCV64 && is_var_arg) && (cesz != 2 || c->tgt.isa == ISA_AARCH64);
        int fp_left = fp_regs_avail - *fp_stream;
        ZcComplexArgRoute route = zc_complex_arg_route(c, layout, legacy_nested, is_var_arg, fp_left);
        if (layout.floating && !is_var_arg && zc_rv32_va_named_cx_ref(c, cesz, variadic, fp_left))
            route = ZC_CX_ARG_RV32_REF;
        bool rv_quad_obj = layout.floating && zc_rv_cx_quad_storage(c, cesz) &&
            (route == ZC_CX_ARG_RV32_REF || route == ZC_CX_ARG_RV64_QUAD_REF);
        if (rv_quad_obj || (arg_is_cx && read_esz == cesz && route == ZC_CX_ARG_RV32_REF)) {
            c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + (int32_t)csz;
            int copy_addr = zc_alloc_temp(c);
            ir_emit_lea(c, copy_addr, BE(c)->fp_reg, -c->loc.stack_frame);
            if (!rv_quad_obj) zc_emit_mem_copy(c, *temp, copy_addr, csz);
            else zc_store_rv_cx_arg(c, copy_addr, *temp, cx_ati, arg_is_cx, read_esz);
            lower_call_cx_word_slot(c, copy_addr, gp_regs_avail, gp_stream, int_arg_idx,
                                    int_spill_offsets, int_spill_stack_pos, stack_arg_count);
            c->expr.is_float = 0; return true;
        }
        if (layout.floating) {
            int r_val = TEMP_NONE, i_val = TEMP_NONE;
            if (!arg_is_cx) {
                r_val = (*temp);
                if (!c->expr.is_float) {
                    int f = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)f, (uint32_t)(*temp));
                    r_val = f;
                }
                i_val = zc_alloc_temp(c);
                ir_emit_fmov_imm(c, (uint32_t)i_val, (int64_t)zc_rodata_double_offset(c, 0.0));
            } else {
                /* Read both halves at the argument's own element
                 * width (no OOB read on mixed-width calls). */
                r_val = zc_cx_load_fp_part(c, (*temp), read_esz, arg_half);
                int o2 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, o2, (int)read_esz);
                int la = zc_alloc_temp(c);
                ir_emit_add(c, la, (*temp), o2);
                i_val = zc_cx_load_fp_part(c, la, read_esz, arg_half);
            }
            if (cesz == 2 && route != ZC_CX_ARG_A64_HFA) {
                int obj = zc_cx_half_object(c, r_val, i_val, arg_half);
                zc_cx_half_call_obj(c, obj, is_var_arg, fp_arg_idx, fp_stream, fp_regs_avail,
                    fp_spill_offsets, fp_spill_stack_pos, gp_regs_avail, gp_stream, int_arg_idx,
                    int_spill_offsets, int_spill_stack_pos, stack_arg_count);
                c->expr.is_float = 0; return true;
            }
            if (cesz == 16 && x87_ext) { /* SysV MEMORY class: 32B stack object, 80-bit parts */
                int32_t half_slot[2]; for (int half = 0; half < 2; half++) {
                    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8; half_slot[half] = c->loc.stack_frame;
                    ir_emit_fstore(c, (uint32_t)(half ? i_val : r_val), TEMP_NONE, -half_slot[half]); }
                c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 32;
                int32_t arg_slot = c->loc.stack_frame; int z8 = zc_alloc_temp(c); ir_emit_mov_imm(c, z8, 0);
                for (int ch = 0; ch < 4; ch++) ir_emit_store(c, z8, BE(c)->fp_reg, -(arg_slot - ch * 8));
                zc_x87_ld_out(c, -half_slot[0], -arg_slot);
                zc_x87_ld_out(c, -half_slot[1], -(arg_slot - 16));
                if ((*stack_arg_count) & 1) (*stack_arg_count)++;
                for (int ch = 0; ch < 4 && (*int_arg_idx) < IR_CALL_MAX_ARGS; ch++) {
                    int_spill_stack_pos[(*int_arg_idx)] = (uint8_t)((*stack_arg_count)++);
                    int_spill_offsets[(*int_arg_idx)] = arg_slot - ch * 8; (*int_arg_idx)++; }
                c->expr.is_float = 0; return true; }
            if (route == ZC_CX_ARG_A64_HFA) {
                /* Sprint 974: AAPCS64 floating _Complex is a two-lane HFA. Marshal the
                 * raw object when the widths match so quad parts cross bit-exact. */
                int src = (*temp);
                if (!arg_is_cx || read_esz != cesz || cesz == 16 || cesz == 2) {
                    /* Sprint 985: quad objects hold binary128 and half parts
                     * go in h registers, so build those from the model parts. */
                    int half_kind = cesz == 2 ? (param_is_cx && cx_formal->base ? zc_cx_elem_half_zt(cx_formal->base) : arg_half) : 0;
                    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + (int32_t)csz;
                    src = zc_alloc_temp(c);
                    ir_emit_lea(c, src, BE(c)->fp_reg, -c->loc.stack_frame);
                    if (cesz == 16) zc_cx_double_to_quad(c, src, r_val);
                    else zc_cx_store_fp_part(c, src, r_val, cesz, half_kind);
                    int o2 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, o2, (int)cesz);
                    int sa = zc_alloc_temp(c);
                    ir_emit_add(c, sa, src, o2);
                    if (cesz == 16) zc_cx_double_to_quad(c, sa, i_val);
                    else zc_cx_store_fp_part(c, sa, i_val, cesz, half_kind);
                }
                /* Sprint 985: an HFA past the FP window needs its stack slots. */
                ZcA64VarHfa hfa = { .lane_bytes = (uint8_t)cesz, .lanes = 2,
                                    .stack_slots = (unsigned)((csz + 7) / 8),
                                    .stack_alignment_slots = cesz == 16 ? 2 : 1 };
                zc_a64_call_var_hfa(c, src, hfa, fp_arg_idx, fp_stream, fp_regs_avail,
                                    fp_spill_offsets, fp_spill_stack_pos,
                                    int_arg_idx, int_spill_offsets, int_spill_stack_pos,
                                    stack_arg_count);
                c->expr.is_float = 0; return true;
            }
            if (route == ZC_CX_ARG_RV32_REF) {
                int box = zc_rv32_box_cx_double(c, r_val, i_val);
                lower_call_cx_word_slot(c, box, gp_regs_avail, gp_stream, int_arg_idx,
                                        int_spill_offsets, int_spill_stack_pos, stack_arg_count);
                c->expr.is_float = 0; return true;
            }
            if (route == ZC_CX_ARG_RV64_QUAD_REF) {
                /* Sprint 974: psABI _Complex long double / _Float128 is by
                 * reference: a slot pointing at a binary128 caller copy. */
                c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 32;
                int copy_addr = zc_alloc_temp(c);
                ir_emit_lea(c, copy_addr, BE(c)->fp_reg, -c->loc.stack_frame);
                zc_cx_double_to_quad(c, copy_addr, r_val);
                int o2 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, o2, 16);
                int ca = zc_alloc_temp(c);
                ir_emit_add(c, ca, copy_addr, o2);
                zc_cx_double_to_quad(c, ca, i_val);
                lower_call_cx_word_slot(c, copy_addr, gp_regs_avail, gp_stream, int_arg_idx,
                                        int_spill_offsets, int_spill_stack_pos, stack_arg_count);
                c->expr.is_float = 0; return true;
            }
            if (route == ZC_CX_ARG_RV64_GP) {
                /* Sprint 974: an anonymous or non-fitting floating _Complex
                 * goes whole in the GP stream, never split. */
                if (zc_complex_rv64_gp_words(cesz) == 1) {
                    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
                    int32_t slot = c->loc.stack_frame;
                    int sa = zc_alloc_temp(c);
                    ir_emit_lea(c, sa, BE(c)->fp_reg, -slot);
                    ir_emit_vstoress(c, (uint32_t)sa, (uint32_t)r_val);
                    int o4 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, o4, 4);
                    int sa2 = zc_alloc_temp(c);
                    ir_emit_add(c, sa2, sa, o4);
                    ir_emit_vstoress(c, (uint32_t)sa2, (uint32_t)i_val);
                    int wv = zc_alloc_temp(c);
                    ir_emit_load(c, wv, BE(c)->fp_reg, -slot);
                    lower_call_cx_word_slot(c, wv, gp_regs_avail, gp_stream, int_arg_idx,
                                            int_spill_offsets, int_spill_stack_pos, stack_arg_count);
                } else {
                    for (int half = 0; half < 2; half++) {
                        c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
                        int32_t slot = c->loc.stack_frame;
                        ir_emit_fstore(c, (uint32_t)(half ? i_val : r_val), TEMP_NONE, -slot);
                        int wv = zc_alloc_temp(c);
                        ir_emit_load(c, wv, BE(c)->fp_reg, -slot);
                        lower_call_cx_word_slot(c, wv, gp_regs_avail, gp_stream, int_arg_idx,
                                                int_spill_offsets, int_spill_stack_pos, stack_arg_count);
                    }
                }
                c->expr.is_float = 0; return true;
            }
            if ((is_var_arg || a32_named_cx_double || (zc_vfp_arg_abi(c) && cesz == 4 &&
                                zc_a32_base_pcs(c, variadic))) &&
                zc_target_is_32bit(c) &&
                zc_target_traits(c)->vararg_floats_in_gpr) {
                /* Sprint 732: named AArch32 variadic _Complex float
                 * also rides the core-word stream (base PCS). */
                /* Sprint 472: variadic floating complex on AAPCS32/
                 * ILP32 - the callee's 32-bit va_list has no FP
                 * stream, so the halves travel in the GP stream.
                 * _Complex float: one 4-byte word per half (float
                 * bits, like the psABI composite rule). _Complex
                 * double: one even-aligned register pair per half,
                 * like a scalar double var arg. On AArch32 this also
                 * splits a named _Complex double between r2:r3 and the
                 * stack when only that core pair remains. */
                for (int half = 0; half < 2; half++) {
                    int hv = (half == 0) ? r_val : i_val;
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    int32_t slot = c->loc.stack_frame;
                    if (cesz == 4) {
                        int sa = zc_alloc_temp(c);
                        ir_emit_lea(c, sa, BE(c)->fp_reg, -slot);
                        ir_emit_vstoress(c, (uint32_t)sa, (uint32_t)hv);
                        int_spill_stack_pos[(*int_arg_idx)] = ((*gp_stream) < gp_regs_avail) ? 255 : (uint8_t)((*stack_arg_count)++);
                        (*gp_stream)++;
                        int_spill_offsets[(*int_arg_idx)] = slot;
                        (*int_arg_idx)++;
                    } else {
                        ir_emit_fstore(c, (uint32_t)hv, TEMP_NONE, -slot);
                        zc_ilp32_va_pair_place(c, slot, gp_regs_avail, gp_stream, int_arg_idx,
                                                 int_spill_offsets, int_spill_stack_pos, stack_arg_count);
                    }
                }
            } else if (layout.fp_units == 1) {
                /* psABI: _Complex float travels in ONE FP
                 * slot - the register's low 32 bits hold the
                 * real half and the HIGH 32 bits the
                 * imaginary half (an 8-byte bit pattern that
                 * matches the {real, imag} object layout).
                 * The preamble's 8-byte load puts the whole
                 * pattern in one XMM (glibc csinf reads the
                 * imag from the high 32 of xmm0). */
                fp_spill_stack_pos[(*fp_arg_idx)] = ((*fp_stream) < fp_regs_avail) ? 255 : (uint8_t)((*stack_arg_count)++);
                (*fp_stream)++;
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += 8;
                fp_spill_offsets[(*fp_arg_idx)] = c->loc.stack_frame;
                int sa = zc_alloc_temp(c);
                ir_emit_lea(c, sa, BE(c)->fp_reg, -fp_spill_offsets[(*fp_arg_idx)]);
                ir_emit_vstoress(c, (uint32_t)sa, (uint32_t)r_val); /* lo32 = real */
                int o4 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, o4, 4);
                int sa2 = zc_alloc_temp(c);
                ir_emit_add(c, sa2, sa, o4);
                ir_emit_vstoress(c, (uint32_t)sa2, (uint32_t)i_val); /* hi32 = imag */
                (*fp_arg_idx)++;
            } else {
                /* Two halves (_Complex double, RV32 _Complex float): a slot each. */
                int kept = zc_call_cx_park(c, cesz, fp_regs_avail, fp_stream);
                for (int half = 0; half < 2; half++) {
                    int hv = (half == 0) ? r_val : i_val;
                    if (zc_cx32_call_half(c, cesz, hv, fp_regs_avail, fp_stream,
                            fp_arg_idx, fp_spill_offsets, fp_spill_stack_pos,
                            gp_regs_avail, gp_stream, int_arg_idx,
                            int_spill_offsets, int_spill_stack_pos,
                            stack_arg_count)) continue;
                    /* Sprint 974: spill at element width with the FP
                     * slot width tag, so a _Complex float half reloads
                     * as flw (NaN-boxed) on RISC-V, not as the low
                     * bytes of a double. */
                    zc_call_spill_fp(c, hv, cesz == 4, is_var_arg, fp_arg_idx,
                                     fp_stream, fp_regs_avail, stack_arg_count,
                                     fp_spill_offsets, fp_spill_stack_pos);
                }
                if (kept >= 0) *fp_stream = kept;
            }
        } else {
            /* Integer complex argument in GPR(s) */
            if (!arg_is_cx) {
                int r_val = (*temp);
                if (c->expr.is_float) {
                    r_val = zc_alloc_temp(c);
                    ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = r_val,
                                       .temp_src1 = (*temp), .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                }
                if (zc_target_is_32bit(c) && csz > 4) {
                    /* 32-bit: the real part in word 0, every other word zero. */
                    if (c->tgt.isa == ISA_AARCH32 && *gp_stream == 3 && *stack_arg_count > 0) {
                        int dummy = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, dummy, 0);
                        lower_call_cx_word_slot(c, dummy, gp_regs_avail, gp_stream, int_arg_idx,
                                                int_spill_offsets, int_spill_stack_pos, stack_arg_count);
                    }
                    lower_call_cx_word_slot(c, r_val, gp_regs_avail, gp_stream, int_arg_idx, int_spill_offsets, int_spill_stack_pos, stack_arg_count);
                    for (size_t w = 1; w < csz / 4; w++) {
                        int z0 = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, z0, 0);
                        lower_call_cx_word_slot(c, z0, gp_regs_avail, gp_stream, int_arg_idx, int_spill_offsets, int_spill_stack_pos, stack_arg_count);
                    }
                } else if (csz <= 8) {
                    int_spill_stack_pos[(*int_arg_idx)] = ((*gp_stream) < gp_regs_avail) ? 255 : (uint8_t)((*stack_arg_count)++);
                    (*gp_stream)++;
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    int32_t slot = c->loc.stack_frame;
                    ir_emit_store(c, r_val, BE(c)->fp_reg, -slot);
                    if ((*int_arg_idx) < IR_CALL_MAX_ARGS) {
                        int_spill_offsets[(*int_arg_idx)] = slot;
                        (*int_arg_idx)++;
                    }
                } else {
                    int_spill_stack_pos[(*int_arg_idx)] = ((*gp_stream) < gp_regs_avail) ? 255 : (uint8_t)((*stack_arg_count)++);
                    (*gp_stream)++;
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    int32_t slot0 = c->loc.stack_frame;
                    ir_emit_store(c, r_val, BE(c)->fp_reg, -slot0);
                    if ((*int_arg_idx) < IR_CALL_MAX_ARGS) {
                        int_spill_offsets[(*int_arg_idx)] = slot0;
                        (*int_arg_idx)++;
                    }

                    int val1 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, val1, 0);
                    int_spill_stack_pos[(*int_arg_idx)] = ((*gp_stream) < gp_regs_avail) ? 255 : (uint8_t)((*stack_arg_count)++);
                    (*gp_stream)++;
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    int32_t slot1 = c->loc.stack_frame;
                    ir_emit_store(c, val1, BE(c)->fp_reg, -slot1);
                    if ((*int_arg_idx) < IR_CALL_MAX_ARGS) {
                        int_spill_offsets[(*int_arg_idx)] = slot1;
                        (*int_arg_idx)++;
                    }
                }
            } else if (zc_target_is_32bit(c) && csz > 4) {
                /* 32-bit: every 4-byte word of the object is its own register or stack word. */
                if (c->tgt.isa == ISA_AARCH32 && *gp_stream == 3 && *stack_arg_count > 0) {
                    int dummy = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, dummy, 0);
                    lower_call_cx_word_slot(c, dummy, gp_regs_avail, gp_stream, int_arg_idx,
                                            int_spill_offsets, int_spill_stack_pos, stack_arg_count);
                }
                for (size_t w = 0; w < csz / 4; w++) {
                    int wa = (*temp);
                    if (w > 0) {
                        int wo = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, wo, (int)(4 * w));
                        wa = zc_alloc_temp(c);
                        ir_emit_add(c, wa, (*temp), wo);
                    }
                    int wv = zc_alloc_temp(c);
                    ir_emit_load_32(c, wv, wa);
                    lower_call_cx_word_slot(c, wv, gp_regs_avail, gp_stream, int_arg_idx, int_spill_offsets, int_spill_stack_pos, stack_arg_count);
                }
            } else if (csz <= 8) {
                int val = zc_alloc_temp(c);
                if (csz == 2) ir_emit_load_16(c, val, (*temp));
                else if (csz == 4) ir_emit_load_32(c, val, (*temp));
                else ir_emit_deref(c, val, (*temp));
                int_spill_stack_pos[(*int_arg_idx)] = ((*gp_stream) < gp_regs_avail) ? 255 : (uint8_t)((*stack_arg_count)++);
                (*gp_stream)++;
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += 8;
                int32_t slot = c->loc.stack_frame;
                ir_emit_store(c, val, BE(c)->fp_reg, -slot);
                if ((*int_arg_idx) < IR_CALL_MAX_ARGS) {
                    int_spill_offsets[(*int_arg_idx)] = slot;
                    (*int_arg_idx)++;
                }
            } else {
                /* 16B integer complex: 2 GPRs (real then imag) */
                int cx_kept = *gp_stream;
                bool cx_whole = zc_cx_int_pair_spills(c, 16, *callee_fn && (*callee_fn)->is_ms_abi, *gp_stream, gp_regs_avail);
                if (cx_whole) *gp_stream = gp_regs_avail;
                int val0 = zc_alloc_temp(c);
                ir_emit_deref(c, val0, (*temp));
                int_spill_stack_pos[(*int_arg_idx)] = ((*gp_stream) < gp_regs_avail) ? 255 : (uint8_t)((*stack_arg_count)++);
                (*gp_stream)++;
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += 8;
                int32_t slot0 = c->loc.stack_frame;
                ir_emit_store(c, val0, BE(c)->fp_reg, -slot0);
                if ((*int_arg_idx) < IR_CALL_MAX_ARGS) {
                    int_spill_offsets[(*int_arg_idx)] = slot0;
                    (*int_arg_idx)++;
                }
                int o2 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, o2, (int)cesz);
                int a2 = zc_alloc_temp(c);
                ir_emit_add(c, a2, (*temp), o2);
                int val1 = zc_alloc_temp(c);
                ir_emit_deref(c, val1, a2);
                int_spill_stack_pos[(*int_arg_idx)] = ((*gp_stream) < gp_regs_avail) ? 255 : (uint8_t)((*stack_arg_count)++);
                (*gp_stream)++;
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += 8;
                int32_t slot1 = c->loc.stack_frame;
                ir_emit_store(c, val1, BE(c)->fp_reg, -slot1);
                if ((*int_arg_idx) < IR_CALL_MAX_ARGS) {
                    int_spill_offsets[(*int_arg_idx)] = slot1;
                    (*int_arg_idx)++;
                }
                if (cx_whole && c->tgt.isa == ISA_X86_64) *gp_stream = cx_kept;
            }
        }
        return true;
    }
    return false;
}

/* Sprint 401: Microsoft x64 argument placement: assigns the argument its fixed slot (register for the first four, stack after) and spills it. Returns true when the argument was handled and the loop advances. */
static bool lower_call_arg_ms_abi(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef arg, const ZeroCCType *pt, bool abi_float_arg, bool arg_is_f32_va, ZeroCCASTNode *arg_node, int *fp_arg_idx, int32_t *fp_spill_offsets, uint8_t *fp_spill_stack_pos, int *int_arg_idx, int32_t *int_spill_offsets, uint8_t *int_spill_stack_pos, bool is_callee_variadic, int *ms_slot, int named_params, int param_idx, int *stack_arg_count, int temp) {
    int slot = (*ms_slot)++;
    bool is_var_arg = is_callee_variadic && (param_idx > named_params);
    uint8_t spos = (slot < 4) ? (uint8_t)(240 + slot) : (uint8_t)(slot - 4);
    if (slot >= 4 && (slot - 4 + 1 > (*stack_arg_count))) {
        (*stack_arg_count) = slot - 4 + 1;
    }

    if (c->expr.is_float) {
        c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
        c->loc.stack_frame += 8;
        int32_t f_slot = c->loc.stack_frame;
        if ((abi_float_arg && !is_var_arg) || arg_is_f32_va) {
            int sa = zc_alloc_temp(c);
            ir_emit_lea(c, sa, BE(c)->fp_reg, -f_slot);
            ir_emit_vstoress(c, (uint32_t)sa, (uint32_t)temp);
        } else {
            ir_emit_fstore(c, (uint32_t)temp, TEMP_NONE, -f_slot);
        }
        if ((*fp_arg_idx) < IR_CALL_MAX_ARGS) {
            fp_spill_stack_pos[(*fp_arg_idx)] = spos;
            fp_spill_offsets[(*fp_arg_idx)] = f_slot;
            (*fp_arg_idx)++;
        }
        if (is_var_arg && slot < 4) {
            int int_val = zc_alloc_temp(c);
            ir_emit_load(c, int_val, BE(c)->fp_reg, -f_slot);
            if ((*int_arg_idx) < IR_CALL_MAX_ARGS) {
                int_spill_stack_pos[(*int_arg_idx)] = spos;
                int_spill_offsets[(*int_arg_idx)] = f_slot;
                (*int_arg_idx)++;
            }
        }
    } else {
        size_t arg_struct_sz = 0;
        bool is_struct = false;
        int src_addr = TEMP_NONE;
        if (arg_node && arg_node->tag == NODE_IDENT && (zero_cc_find_local(c, arg_node->s.str) || find_global_var(c, arg_node->s.str))) {
            ZeroCCSym *asym = zero_cc_find_local(c, arg_node->s.str);
            if (asym && (asym->type.tag == TYPE_STRUCT || asym->type.tag == TYPE_UNION)) {
                arg_struct_sz = asym->type.size;
                is_struct = true;
                src_addr = zc_sym_addr(c, asym, 0); /* Sprint 579: capture mirror */
            } else if (!asym) {
                ZeroCCGlobalVar *gv = find_global_var(c, arg_node->s.str);
                if (gv && (gv->type.tag == TYPE_STRUCT || gv->type.tag == TYPE_UNION)) {
                    arg_struct_sz = gv->type.size;
                    is_struct = true;
                    src_addr = zc_alloc_temp(c);
                    ir_emit_global_addr(c, src_addr, gv);
                }
            }
        } else if (arg_node) {
            TypeInfo *ati = ast_node_get_typeinfo(c, arg_node);
            if (ati && (ati->kind == TYPE_KIND_STRUCT || ati->kind == TYPE_KIND_UNION)) {
                arg_struct_sz = type_size(ati);
                is_struct = true;
                /* A record that fits a register may arrive as its value (a
                 * call result, say): `temp` is then not an address. */
                if (zc_record_expr_is_addr(c, arena, arg))
                    src_addr = temp;
                else if (arg_struct_sz == 3 || (arg_struct_sz >= 5 && arg_struct_sz <= 7))
                    src_addr = zc_spill_word_addr(c, temp);
                else if (arg_struct_sz > 8)
                    src_addr = zc_call_pair_object(c, temp);
            }
        }

        /* Vectors, _Complex, __int128: 1/2/4/8 bytes in the slot, else by reference. */
        TypeInfo *vti = !is_struct && arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
        if (vti && type_is_vector(vti) && (!pt || zero_cc_type_is_vector(pt))) {
            if (ast_expr_is_vector_addr(c, arena, arg)) {
                arg_struct_sz = type_size(vti);
                is_struct = true;
                src_addr = temp;
            }
        } else if (vti && vti->kind == TYPE_KIND_COMPLEX && (!pt || zero_cc_type_is_complex(pt))) {
            arg_struct_sz = type_size(vti);
            is_struct = true;
            src_addr = temp;
        } else if (c->expr.is_128 || (pt && (pt->tag == TYPE_INT128 || pt->tag == TYPE_UINT128))) {
            src_addr = zc_call_i128_object(c, temp, vti && (vti->modifiers & TYPE_MOD_UNSIGNED));
            arg_struct_sz = 16;
            is_struct = true;
            c->expr.is_128 = 0;
        }

        if (is_struct && arg_struct_sz != 1 && arg_struct_sz != 2 && arg_struct_sz != 4 && arg_struct_sz != 8) {
            c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
            c->loc.stack_frame += (int32_t)((arg_struct_sz + 7) & ~7);
            int32_t copy_buf_off = c->loc.stack_frame;
            int buf_addr = zc_alloc_temp(c);
            ir_emit_lea(c, buf_addr, BE(c)->fp_reg, -copy_buf_off);
            zc_emit_mem_copy(c, src_addr != TEMP_NONE ? src_addr : temp, buf_addr, arg_struct_sz);

            c->loc.stack_frame += 8;
            int32_t ptr_slot = c->loc.stack_frame;
            ir_emit_store(c, buf_addr, BE(c)->fp_reg, -ptr_slot);
            if ((*int_arg_idx) < IR_CALL_MAX_ARGS) {
                int_spill_stack_pos[(*int_arg_idx)] = spos;
                int_spill_offsets[(*int_arg_idx)] = ptr_slot;
                (*int_arg_idx)++;
            }
        } else {
            int pass_val = temp;
            if (is_struct && src_addr != TEMP_NONE) {
                pass_val = zc_alloc_temp(c);
                if (arg_struct_sz == 1) ir_emit_load_byte(c, pass_val, src_addr);
                else if (arg_struct_sz == 2) ir_emit_load_16(c, pass_val, src_addr);
                else if (arg_struct_sz == 4) ir_emit_load_32(c, pass_val, src_addr);
                else ir_emit_deref(c, pass_val, src_addr);
            }
            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
            c->loc.stack_frame += 8;
            int32_t slot_off = c->loc.stack_frame;
            ir_emit_store(c, pass_val, BE(c)->fp_reg, -slot_off);
            if ((*int_arg_idx) < IR_CALL_MAX_ARGS) {
                int_spill_stack_pos[(*int_arg_idx)] = spos;
                int_spill_offsets[(*int_arg_idx)] = slot_off;
                (*int_arg_idx)++;
            }
        }
    }
    return true;
}

/* Sprint 403: big-struct pointer conversion and shadow copy for one by-value argument */
static void lower_call_arg_big_struct_ptr(ZeroCCCompiler *c, size_t arg_struct_sz, bool *big_mem_arg, int *big_mem_chunks, int big_src_addr, bool *big_struct_ptr_conv, bool emit_vl_shadow, int *temp) {
    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
    int32_t asz = emit_vl_shadow ? 208 : (int32_t)((arg_struct_sz + 7) & ~(size_t)7);
    c->loc.stack_frame += asz;
    int buf_t = zc_alloc_temp(c);
    ir_emit_lea(c, buf_t, BE(c)->fp_reg, -c->loc.stack_frame);
    if (emit_vl_shadow) {
        /* The save region lives in the frame of the
         * ORIGINAL variadic function (the va_list may
         * be forwarded through wrapper frames, e.g.
         * __vprintf_chk -> vprintf), so derive the
         * slot-0 base from the va_list itself:
         * gp_end (ap+8) = slot0 - 48 (6 GP x 8), so
         * slot0 = gp_end + 48. */
        int o8a = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o8a, 8);
        int ap8a = zc_alloc_temp(c);
        ir_emit_add(c, ap8a, big_src_addr, o8a);
        int gpend = zc_alloc_temp(c);
        ir_emit_deref(c, gpend, ap8a);        /* *(ap+8) */
        int o48a = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o48a, 48);
        int save_abs = zc_alloc_temp(c);
        ir_emit_add(c, save_abs, gpend, o48a);
        /* region base = buf + 32 */
        int o32h = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o32h, 32);
        int reg_base = zc_alloc_temp(c);
        ir_emit_add(c, reg_base, buf_t, o32h);
        /* GP region copy: origin slot l at
         * save_abs - 8l -> region + 8l. */
        for (int l = 0; l < 6; l++) {
            int sv = zc_alloc_temp(c);
            int nl = zc_alloc_temp(c);
            ir_emit_mov_imm(c, nl, -8 * l);
            ir_emit_add(c, sv, save_abs, nl);
            int val = zc_alloc_temp(c);
            ir_emit_deref(c, val, sv);
            if (l == 0) {
                ir_emit_store_64(c, (uint32_t)val, (uint32_t)reg_base);
            } else {
                int ol = zc_alloc_temp(c);
                ir_emit_mov_imm(c, ol, 8 * l);
                int dl = zc_alloc_temp(c);
                ir_emit_add(c, dl, reg_base, ol);
                ir_emit_store_64(c, (uint32_t)val, (uint32_t)dl);
            }
        }
        /* FP region copy: origin slot l (8-byte
         * double) at save_abs - 48 - 8l (= gp_end -
         * 8l) -> region + 48 + 16l, high 8 bytes
         * zeroed.  glibc sizes the region for 8 XMMs,
         * so slots 6..7 are zero-filled: an exhausted
         * FP stream (fp_offset 144..176) then reads
         * 0.0 from the shadow instead of running past
         * the buffer. */
        for (int l = 0; l < 8; l++) {
            int val;
            if (l < 6) {
                int sv = zc_alloc_temp(c);
                int nl = zc_alloc_temp(c);
                ir_emit_mov_imm(c, nl, -8 * l);
                ir_emit_add(c, sv, gpend, nl);
                val = zc_alloc_temp(c);
                ir_emit_deref(c, val, sv);
            } else {
                val = zc_alloc_temp(c);
                ir_emit_mov_imm(c, val, 0);
            }
            int ol = zc_alloc_temp(c);
            ir_emit_mov_imm(c, ol, 48 + 16 * l);
            int dl = zc_alloc_temp(c);
            ir_emit_add(c, dl, reg_base, ol);
            ir_emit_store_64(c, (uint32_t)val, (uint32_t)dl);
            int z0 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, z0, 0);
            int oh = zc_alloc_temp(c);
            ir_emit_mov_imm(c, oh, 8);
            int dh = zc_alloc_temp(c);
            ir_emit_add(c, dh, dl, oh);
            ir_emit_store_64(c, (uint32_t)z0, (uint32_t)dh);
        }
        /* gp_offset = (save_abs - gp_ptr): always in
         * [0, 48] (gp_ptr runs from slot 0 down to
         * gp_end = slot 5), and 48 IS the exhausted
         * value glibc needs (48+8 > 48 -> overflow),
         * so no clamp/branch is required.  Branchy
         * clamp patterns here were fragile: at -O1 the
         * redundant-move elimination/LRA dropped the
         * non-exhausted restore and stored (gpd-48) -
         * vprintf-1 printed (null)/segfaulted. */
        int gp0 = zc_alloc_temp(c);
        ir_emit_deref(c, gp0, big_src_addr);       /* *(ap+0) */
        int gpd = zc_alloc_temp(c);
        ir_emit_sub(c, gpd, save_abs, gp0);        /* 8*idx, 0..48 */
        ir_emit_store_32(c, (uint32_t)gpd, (uint32_t)buf_t);
        /* fp_offset = 48 + 16*(FP consumed) = 48 +
         * 2*(gp_end - fp_ptr), always in [48, 176];
         * the 8-slot zero-filled region above makes
         * the exhausted value (176) read 0.0 cleanly -
         * no branch needed. */
        int o16a = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o16a, 16);
        int ap16a = zc_alloc_temp(c);
        ir_emit_add(c, ap16a, big_src_addr, o16a);
        int fp0 = zc_alloc_temp(c);
        ir_emit_deref(c, fp0, ap16a);              /* *(ap+16) */
        int fpd = zc_alloc_temp(c);
        ir_emit_sub(c, fpd, gpend, fp0);           /* 8*idx, 0..48 */
        int fpo = zc_alloc_temp(c);
        ir_emit_shl(c, fpo, fpd, 1);               /* 16 * idx */
        int o48b = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o48b, 48);
        ir_emit_add(c, fpo, o48b, fpo);            /* 48 + 16*idx */
        int o4 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o4, 4);
        int b4 = zc_alloc_temp(c);
        ir_emit_add(c, b4, buf_t, o4);
        ir_emit_store_32(c, (uint32_t)fpo, (uint32_t)b4);
        /* +8: overflow_arg_area = *(ap+32) */
        int o32 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o32, 32);
        int ap32a = zc_alloc_temp(c);
        ir_emit_add(c, ap32a, big_src_addr, o32);
        int ov0 = zc_alloc_temp(c);
        ir_emit_deref(c, ov0, ap32a);
        int o8 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o8, 8);
        int b8 = zc_alloc_temp(c);
        ir_emit_add(c, b8, buf_t, o8);
        ir_emit_store_64(c, (uint32_t)ov0, (uint32_t)b8);
        /* +16: reg_save_area = region base */
        int o16 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o16, 16);
        int b16 = zc_alloc_temp(c);
        ir_emit_add(c, b16, buf_t, o16);
        ir_emit_store_64(c, (uint32_t)reg_base, (uint32_t)b16);
        /* Sprint 158: on x86-64 glibc's va_list
         * parameter is `va_list[1]` - it DECAYS TO A
         * POINTER and travels in one integer register
         * (rsi in vprintf(fmt, ap)), NOT as a 32-byte
         * System V memory argument. Pass the buffer
         * ADDRESS as an ordinary int argument (the
         * hidden-pointer form is the correct glibc
         * boundary even on x86-64): big_struct_ptr_conv
         * suppresses the memory-arg chunk emission and
         * the generic path puts buf_t in the int
         * register stream. (Pushing the 32 B header as
         * 4 memory chunks made glibc's vprintf clean up
         * a different span than we pushed - RSP
         * corruption, segfault on the next call.
         * c-torture execute/vprintf-1 & co.) */
        (*temp) = buf_t;
        (*big_struct_ptr_conv) = true;
        (*big_mem_arg) = false;
        (*big_mem_chunks) = 0;
    } else {
        zc_emit_mem_copy(c, big_src_addr, buf_t, arg_struct_sz);
    }
    if ((*big_struct_ptr_conv)) {
        (*temp) = buf_t;
    } else {
        /* mem-arg chunk 0: first 8 bytes of the shadow
         * header (the value, not a pointer). */
        int val0 = zc_alloc_temp(c);
        ir_emit_deref(c, val0, buf_t);
        (*temp) = val0;
    }
}

/* Sprint 403: remaining register chunks of a by-value struct larger than 8 bytes */
static void lower_call_arg_struct_tail(ZeroCCCompiler *c, bool arg_is_struct_u, ZeroCCASTNode *arg_node, ZeroCCSym *arg_struct_sym, size_t arg_struct_sz, bool big_mem_arg, int big_mem_chunks, int *fp_arg_idx, int fp_regs_avail, int32_t *fp_spill_offsets, uint8_t *fp_spill_stack_pos, int *fp_stream, int gp_regs_avail, int *gp_stream, int *int_arg_idx, int32_t *int_spill_offsets, uint8_t *int_spill_stack_pos, bool is_mem_struct, int mem_arg_chunk_src, int mem_struct_addr, int *stack_arg_count) {
    /* Sprint 158: for x86-64 memory args the slot count is
     * big_mem_chunks - normally (size+7)/8, but the glibc
     * va_list shadow PASSES the 32-byte glibc header
     * (big_mem_chunks = 4) although the source (ZeroCC's
     * own va_list) is larger. Pushing (arg_struct_sz+7)/8
     * slots would leave the callee (glibc) cleaning up a
     * different span than the caller pushed - RSP
     * corruption, segfault (c-torture vprintf-1 & co). */
    if (zc_target_is_32bit(c) && arg_struct_sz <= 8) {
        /* Sprint 442: a 5-8B struct on a 32-bit target is two words; the first
         * word went out as the first slot, the second is its own register or
         * stack word (like the 32-bit integer complex). */
        int w1 = zc_alloc_temp(c);
        /* RV32 compound literal lowering already filled its backing object,
         * but returned only the first word. Read the second from that object
         * rather than from VREG_2, without evaluating the initializer again. */
        ZeroCCSym *word_sym = arg_node && arg_node->tag == NODE_IDENT ? arg_struct_sym : NULL;
        if (c->tgt.isa == ISA_RISCV32 && arg_is_struct_u && arg_node && arg_node->tag == NODE_COMPOUND_LIT)
            word_sym = lowering_local_sym(c, arg_node, arg_node->s.str);
        if (word_sym && arg_node->tag == NODE_COMPOUND_LIT && arg_struct_sz < 8) {
            int addr = zc_sym_addr(c, word_sym, 4);
            w1 = zc_bf_load_bytes(c, addr, 0, (int)(arg_struct_sz - 4) * 8, false);
        } else if (word_sym) {
            zc_sym_load(c, word_sym, 4, w1);
        } else if (is_mem_struct) {
            int o4 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, o4, 4);
            int a4 = zc_alloc_temp(c);
            ir_emit_add(c, a4, mem_struct_addr, o4);
            ir_emit_load_32(c, w1, a4);
        } else {
            ir_emit_mov_reg(c, w1, VREG_2);
        }
        lower_call_cx_word_slot(c, w1, gp_regs_avail, gp_stream, int_arg_idx, int_spill_offsets, int_spill_stack_pos, stack_arg_count);
        return;
    }
    int num_chunks = zc_call_record_chunks(c, arg_is_struct_u && !big_mem_arg ? arg_node : NULL,
        fp_regs_avail, big_mem_arg ? big_mem_chunks : (int)((arg_struct_sz + 7) / 8));
    for (int ch = 1; ch < num_chunks && (*int_arg_idx) < IR_CALL_MAX_ARGS; ch++) {
        int ch_temp = zc_alloc_temp(c);
        /* Sprint 158 (x86-64): an SSE-class unit travels in the FP stream,
         * not the GPR chunk stream. */
        if (arg_is_struct_u && !big_mem_arg &&
            zc_sysv_call_fp_unit(c, ast_node_get_typeinfo(c, arg_node), arg_struct_sym,
                                 is_mem_struct ? mem_struct_addr : (int)TEMP_NONE, ch,
                                 fp_arg_idx, fp_stream, fp_regs_avail, stack_arg_count,
                                 fp_spill_offsets, fp_spill_stack_pos))
            continue;
        int_spill_stack_pos[(*int_arg_idx)] = (big_mem_arg) ? (uint8_t)((*stack_arg_count)++)
                 : ((*gp_stream) < gp_regs_avail) ? 255 : (uint8_t)((*stack_arg_count)++);
        if (!big_mem_arg) (*gp_stream)++;
        if (big_mem_arg && mem_arg_chunk_src != TEMP_NONE) {
            int off_t = zc_alloc_temp(c);
            ir_emit_mov_imm(c, off_t, ch * 8);
            int ch_addr = zc_alloc_temp(c);
            ir_emit_add(c, ch_addr, mem_arg_chunk_src, off_t);
            ir_emit_deref(c, ch_temp, ch_addr);
        } else if (arg_node && arg_node->tag == NODE_IDENT && arg_struct_sym) {
            zc_sym_load(c, arg_struct_sym, ch * 8, ch_temp);
        } else if (is_mem_struct) {
            int off_t = zc_alloc_temp(c);
            ir_emit_mov_imm(c, off_t, ch * 8);
            int ch_addr = zc_alloc_temp(c);
            ir_emit_add(c, ch_addr, mem_struct_addr, off_t);
            int ch_val = zc_alloc_temp(c);
            size_t rem = arg_struct_sz - ch * 8;
            if (rem == 1) ir_emit_load_byte(c, ch_val, ch_addr);
            else if (rem == 2) ir_emit_load_16(c, ch_val, ch_addr);
            else if (rem == 4) ir_emit_load_32(c, ch_val, ch_addr);
            else ir_emit_deref(c, ch_val, ch_addr);
            ch_temp = ch_val;
        } else {
            ir_emit_mov_reg(c, ch_temp, VREG_2);
        }
        c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
        c->loc.stack_frame += 8;
        int_spill_offsets[(*int_arg_idx)] = c->loc.stack_frame;
        ir_emit_store(c, ch_temp, BE(c)->fp_reg, -int_spill_offsets[(*int_arg_idx)]);
        (*int_arg_idx)++;
    }
}

/* The skipped GP must have a slot in the emitter's register stream,
 * but a skipped stack word only needs to advance the stack index. */
static void zc_call_align_vararg_pair(ZeroCCCompiler *c, int gp_regs, int *gp, int *idx,
                                      int32_t *offsets, uint8_t *positions, int *stack) {
    if (*gp < gp_regs && (*gp & 1)) {
        int pad = zc_alloc_temp(c);
        ir_emit_mov_imm(c, pad, 0);
        lower_call_cx_word_slot(c, pad, gp_regs, gp, idx, offsets, positions, stack);
    }
    if (*gp >= gp_regs && (*stack & 1)) (*stack)++;
}

/* Sprint 402: the non-FP argument branch: structs and unions by value (register chunks, hidden pointer, memory copy), vectors, integers and 128-bit scalars are placed in the GPR and stack streams. The loop advances afterwards. */
static void lower_call_arg_by_value(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef arg, ZeroCCASTNode *arg_node, ZeroCCFunction *callee_fn, bool callee_is_ms_abi, int eff_param_count, ZeroCCType *eff_params, int *fp_arg_idx, int fp_regs_avail, int32_t *fp_spill_offsets, uint8_t *fp_spill_stack_pos, int *fp_stream, int gp_regs_avail, int *gp_stream, int *int_arg_idx, int32_t *int_spill_offsets, uint8_t *int_spill_stack_pos, bool is_callee_variadic, int *mem_arg_range_count, int *mem_arg_range_off, bool *mem_arg_range_pending, int *mem_arg_range_pos, int named_params, int param_idx, int *stack_arg_count, int *temp) {
    size_t arg_struct_sz = 0;
    ZeroCCSym *arg_struct_sym = NULL;
    if (arg_node && arg_node->tag == NODE_IDENT && (zero_cc_find_local(c, arg_node->s.str) || find_global_var(c, arg_node->s.str))) {
        arg_struct_sym = zero_cc_find_local(c, arg_node->s.str);
        if (arg_struct_sym && (arg_struct_sym->type.tag == TYPE_STRUCT ||
                               arg_struct_sym->type.tag == TYPE_UNION ||
                               (arg_struct_sym->type.tag == TYPE_USER_0 &&
                                zero_cc_type_is_vector(&arg_struct_sym->type)))) {
            arg_struct_sz = arg_struct_sym->type.size;
        } else if (!arg_struct_sym) {
            ZeroCCGlobalVar *gv = find_global_var(c, arg_node->s.str);
            if (gv && (gv->type.tag == TYPE_STRUCT || gv->type.tag == TYPE_UNION ||
                       (gv->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&gv->type)))) {
                arg_struct_sz = gv->type.size;
            }
        }
    } else if (arg_node) {
        TypeInfo *arg_ti = ast_node_get_typeinfo(c, arg_node);
        if (arg_ti && (arg_ti->kind == TYPE_KIND_STRUCT || arg_ti->kind == TYPE_KIND_UNION ||
                       type_is_vector(arg_ti))) {
            arg_struct_sz = type_size(arg_ti);
        }
    }
    bool is_mem_struct = (arg_struct_sz > 0 &&
                          (zc_record_expr_is_addr(c, arena, arg) ||
                           ast_expr_is_vector_addr(c, arena, arg)));
    int mem_struct_addr = is_mem_struct ? (*temp) : (int)TEMP_NONE;
    TypeInfo *vec_ty = arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
    bool var_vec8 = is_mem_struct && arg_struct_sz == 8 && vec_ty &&
                    type_is_vector(vec_ty) && is_callee_variadic && param_idx > named_params;
    /* named or unnamed, an 8-byte vector is SSE class (Sprint 1306) */
    bool sysv_vec8 = is_mem_struct && arg_struct_sz == 8 && vec_ty && type_is_vector(vec_ty) && c->tgt.isa == ISA_X86_64 && !callee_is_ms_abi && !c->is_win64_abi && (var_vec8 || !zc_sysv_vec8_in_memory(vec_ty));
    bool vec8_stack = sysv_vec8 && (zc_sysv_vec8_in_memory(vec_ty) || *fp_stream >= fp_regs_avail);
    if (sysv_vec8 && !vec8_stack) {
        zc_call_spill_vec8(c, mem_struct_addr, fp_arg_idx, fp_stream, fp_regs_avail,
                           stack_arg_count, fp_spill_offsets, fp_spill_stack_pos);
        return;
    }
    bool ilp32_vec8 = (var_vec8 || (c->tgt.isa == ISA_AARCH32 && is_mem_struct &&
                       arg_struct_sz == 8 && vec_ty && type_is_vector(vec_ty) &&
                       is_callee_variadic)) && zc_target_is_32bit(c);
    const Abi32A32PairRule *a32_unit8 = is_callee_variadic && param_idx > named_params
        ? zc_a32_unnamed_unit8_rule(c, vec_ty) : NULL;
    /* SysV ABI: a by-value struct/union argument LARGER
     * than 16 bytes is passed by hidden pointer (one GP
     * slot), not as a chunk stream - a 128KB struct must
     * not become 16K register/stack arguments (c-torture
     * execute/pr23135). The caller copies the value into
     * a stack buffer and passes its address; the callee
     * prologue reads the pointer back and copies.
     * Vector arguments keep the chunk convention. */
    bool arg_is_struct_u = false;
    if (arg_node && arg_node->tag == NODE_IDENT && arg_struct_sym) {
        arg_is_struct_u = (arg_struct_sym->type.tag == TYPE_STRUCT ||
                           arg_struct_sym->type.tag == TYPE_UNION);
    } else if (arg_node) {
        TypeInfo *ati = ast_node_get_typeinfo(c, arg_node);
        arg_is_struct_u = (arg_struct_sz > 0 && ati &&
                           (ati->kind == TYPE_KIND_STRUCT ||
                            ati->kind == TYPE_KIND_UNION));
    }
    /* Past 16 bytes, outside SysV, a vector travels like a record its size. */
    if (arg_struct_sz > 16 && c->tgt.isa != ISA_X86_64 && vec_ty && type_is_vector(vec_ty))
        arg_is_struct_u = true;
    /* AAPCS64 C.10-C.13: even start when 16-aligned; never split at x7. */
    /* A vector record (Sprint 1312) is placed and copied like its vector. */
    if (arg_is_struct_u && arg_struct_sz == 16 && !callee_is_ms_abi &&
        zc_call_arg_vector_class(c, arg_struct_sym, arg_node)) {
        if (!is_mem_struct)
            mem_struct_addr = arg_struct_sym ? zc_sym_addr(c, arg_struct_sym, 0) : zc_call_pair_object(c, *temp);
        is_mem_struct = true;
        arg_is_struct_u = false;
    }
    if (c->tgt.isa == ISA_AARCH64 && arg_is_struct_u && arg_struct_sz == 16 &&
        zc_a64_even_arg(c, arg_struct_sym ? &arg_struct_sym->type : NULL, vec_ty))
        zc_call_align_vararg_pair(c, gp_regs_avail, gp_stream, int_arg_idx, int_spill_offsets, int_spill_stack_pos, stack_arg_count);
    if (c->tgt.isa == ISA_AARCH64 && arg_is_struct_u && arg_struct_sz > 8 && arg_struct_sz <= 16 && *gp_stream == gp_regs_avail - 1)
        *gp_stream = gp_regs_avail;
    /* RV64 allows an unaligned two-word aggregate to straddle a7 and
     * the stack, but an explicitly 16-aligned pair cannot straddle. */
    if (c->tgt.isa == ISA_RISCV64 && is_callee_variadic && param_idx > named_params &&
        arg_struct_sz == 16 && vec_ty && (arg_is_struct_u || type_is_vector(vec_ty)) && type_align(vec_ty) > 8)
        zc_call_align_vararg_pair(c, gp_regs_avail, gp_stream, int_arg_idx,
                                  int_spill_offsets, int_spill_stack_pos, stack_arg_count);
    /* RV64: a 16-byte-aligned value wholly on the stack starts an even slot. */
    if (c->tgt.isa == ISA_RISCV64 && *gp_stream >= gp_regs_avail && (*stack_arg_count & 1)) {
        const ZeroCCType *pf = param_idx >= 1 && param_idx <= eff_param_count ? &eff_params[param_idx - 1] : NULL;
        if (pf ? pf->size == 16 && pf->align == 16
               : vec_ty && type_size(vec_ty) == 16 && type_align(vec_ty) == 16) (*stack_arg_count)++;
    }
    bool big_struct_ptr_conv = false;
    bool big_mem_arg = false;    /* Sprint 158 (x86-64): >16B struct arg
                                  * rides the CALLER STACK as a value
                                  * (System V memory argument), not a
                                  * hidden pointer. */
    int big_mem_chunks = 0;     /* 8-byte stack slots the value occupies */
    bool big_mem_range = false; /* > inline chunk cap: one range entry */
    int big_src_addr = TEMP_NONE;
    /* Sprint 527: an aggregate containing long double is MEMORY class
     * at any size on SysV x86-64 (struct { long double x; } is 16B). */
    bool arg_ld_mem = false;
    if (arg_is_struct_u && c->tgt.isa == ISA_X86_64 && !callee_is_ms_abi) {
        const ZeroCCType *lst = NULL;
        if (arg_struct_sym) lst = &arg_struct_sym->type;
        else if (param_idx >= 1 && param_idx <= eff_param_count)
            lst = &eff_params[param_idx - 1];
        else if (arg_node) {
            TypeInfo *ati = ast_node_get_typeinfo(c, arg_node);
            if (ati && ati->details.record.tag)
                lst = zero_cc_find_struct(c, ati->details.record.tag);
        }
        arg_ld_mem = zc_abi_x87_record_arg(c, lst);
    }
    bool arg_pair_spills = zc_call_record_spills(c, arg_is_struct_u && !arg_ld_mem ? arg_node : NULL,
        arg_struct_sz, callee_is_ms_abi, *gp_stream, gp_regs_avail, *fp_stream, fp_regs_avail);
    if ((arg_struct_sz > zero_cc_abi_agg_ref_threshold(c, !arg_is_struct_u) || arg_ld_mem || arg_pair_spills) && (arg_is_struct_u || zc_target_is_32bit(c))) {
        if (zc_target_traits(c)->pass_large_struct_by_value_on_stack) {
            /* System V AMD64: a by-value struct/union LARGER than
             * 16 bytes is a MEMORY-class argument - the CALLER lays
             * the value on the stack (first such arg at RSP+0, packed
             * in argument order) and consumes NO register.  The
             * pre-Sprint-158 hidden-pointer convention was
             * zerocc-internal only; gcc callers/callees pass the
             * value in memory (test/abi_interop s05/s06/s07). */
            big_mem_arg = true;
            big_mem_chunks = (int)zc_group_layout(arg_struct_sz, 8, 8).units;
            if (big_mem_chunks > ABI_MAX_INLINE_MEM_CHUNKS) {
                /* 16K+ chunks (c-torture execute/pr23135's 128KB
                 * struct) would blow the OP_CALL_ARG stream: a
                 * single range entry (is_fp=4) carries
                 * (pos_start, count, source frame offset) and the
                 * call emitters block-copy it. */
                big_mem_range = true;
            }
        }
        if (arg_node && arg_node->tag == NODE_IDENT && arg_struct_sym) {
            big_src_addr = zc_alloc_temp(c);
            big_src_addr = zc_sym_addr(c, arg_struct_sym, 0);
        } else if (arg_node && arg_node->tag == NODE_IDENT && !arg_struct_sym && find_global_var(c, arg_node->s.str)) {
            ZeroCCGlobalVar *bgv = find_global_var(c, arg_node->s.str);
            if (bgv && (bgv->type.tag == TYPE_STRUCT || bgv->type.tag == TYPE_UNION)) {
                big_src_addr = zc_alloc_temp(c);
                ir_emit_global_addr(c, big_src_addr, bgv);
            }
        } else if (is_mem_struct) {
            /* call result / compound literal / deref / index:
             * `temp` already holds the value's address. */
            big_src_addr = (*temp);
        }
        if (big_src_addr == TEMP_NONE && arg_pair_spills) big_src_addr = zc_call_pair_object(c, *temp);
        if (big_src_addr != TEMP_NONE && !big_mem_arg) big_struct_ptr_conv = true;
        /* Sprints 1435/1436: a variadic callee takes composites by value in
         * the word stream, named or unnamed. */
        TypeInfo *va_ti = arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
        if (big_struct_ptr_conv && is_callee_variadic &&
            zc_a32_variadic_by_value(c, va_ti)) {
            unsigned words = (unsigned)((arg_struct_sz + 3) / 4);
            int slot = c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) +
                                            (int)((arg_struct_sz + 7) & ~(size_t)7);
            zc_a32_spill_stack_words(c, big_src_addr, slot, words);
            zc_a32_align8_composite_pad(c, zc_a32_dword_aligned_ti(c, va_ti) ? 8 : 4,
                gp_regs_avail, gp_stream, int_arg_idx, int_spill_offsets, int_spill_stack_pos,
                stack_arg_count, NULL);
            for (unsigned w = 0; w < words; w++) {
                int word = zc_alloc_temp(c);
                ir_emit_load(c, word, BE(c)->fp_reg, -(slot - (int)(4 * w)));
                lower_call_cx_word_slot(c, word, gp_regs_avail, gp_stream, int_arg_idx,
                    int_spill_offsets, int_spill_stack_pos, stack_arg_count);
            }
            return;
        }
    }
    /* SysV x86-64: a vector argument that cannot take the
     * ZC_FPSLOT_V* register path below - past the SSE
     * register window, past the 16-entry FP-spill table,
     * or wider than the enabled ISAs hold in one register -
     * is a MEMORY-class argument, exactly like a >16B
     * struct: the value rides the CALLER STACK in argument
     * order and consumes NO register. */
    if (!big_mem_arg && !arg_is_struct_u && is_mem_struct &&
        arg_struct_sz >= 16 &&
        zc_target_traits(c)->pass_large_struct_by_value_on_stack &&
        !callee_is_ms_abi) {
        bool is_vec_m = zc_call_arg_vector_class(c, arg_struct_sym, arg_node);
        if (is_vec_m) {
            bool width_in_reg = (arg_struct_sz == 16) ||
                                (arg_struct_sz == 32 && c->tgt.has_avx) ||
                                (arg_struct_sz == 64 && c->tgt.has_avx512f);
            /* SysV: an UNNAMED (variadic) __m256/__m512 is always passed
             * in memory - the callee's save area only holds xmm. */
            bool unnamed_wide_vec = arg_struct_sz >= 32 && is_callee_variadic &&
                                    (param_idx > named_params);
            bool reg_path = width_in_reg && !unnamed_wide_vec &&
                            (*fp_stream) < fp_regs_avail && (*fp_arg_idx) < 16;
            /* Only widths the enabled ISAs hold in one register
             * take this path: an un-enabled width (e.g. __m512
             * under `#pragma GCC target` without -mavx512f)
             * keeps the legacy chunk convention both sides use. */
            if ((width_in_reg || arg_struct_sz > 16) && !reg_path) {
                big_mem_arg = true;
                big_mem_chunks = (int)((arg_struct_sz + 7) / 8);
                if (big_mem_chunks > ABI_MAX_INLINE_MEM_CHUNKS) {
                    big_mem_range = true;
                }
                /* SysV: a stack argument keeps its type
                 * alignment - the callee may read it with an
                 * aligned vector load (gcc relies on this).
                 * Round the slot index up to the width and
                 * make the function realign its frame so the
                 * outgoing area base meets the alignment. */
                (*stack_arg_count) = ((*stack_arg_count) + big_mem_chunks - 1) &
                                  ~(big_mem_chunks - 1);
                if ((int32_t)arg_struct_sz > c->lowering.max_outgoing_align)
                    c->lowering.max_outgoing_align = (int32_t)arg_struct_sz;
                big_src_addr = mem_struct_addr;
            }
        }
    }
    /* The x86-64 libc bridge repacks ZeroCC's descending spill slots
     * into libc's ascending register save area. Internal consumers keep
     * the five-pointer cursor; the bridge has limited overflow support. */
    TypeInfo *vati = arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
    bool arg_is_vl = (vati && vati->kind == TYPE_KIND_STRUCT &&
                      vati->details.record.tag &&
                      (strcmp(vati->details.record.tag, "va_list") == 0 ||
                       strcmp(vati->details.record.tag, "__builtin_va_list") == 0) &&
                      vati->details.record.size > 16);
    bool callee_extern_vl = (callee_fn != NULL && callee_fn->is_prototype && zc_is_libc_va_list_fn(callee_fn->name));
    bool emit_vl_shadow = (arg_is_vl && callee_extern_vl && zc_target_traits(c)->has_sysv_va_list);
    bool mem_arg_range_done = false;  /* range entry covers all chunks */
    int mem_arg_chunk_src = TEMP_NONE; /* per-chunk source address (x86-64 mem arg) */
    /* Sprint 527: a >16B struct with long double members crosses SysV as a
     * MEMORY object with true 80-bit slots. Convert in a private frame
     * buffer, never in place: the caller's object keeps the internal
     * double-model form. The callee prologue converts inbound. */
    if (big_mem_arg && big_src_addr != TEMP_NONE &&
        c->tgt.isa == ISA_X86_64 && !callee_is_ms_abi) {
        const ZeroCCType *st = NULL;
        if (arg_struct_sym) st = &arg_struct_sym->type;
        else if (param_idx >= 1 && param_idx <= eff_param_count &&
                 (eff_params[param_idx - 1].tag == TYPE_STRUCT ||
                  eff_params[param_idx - 1].tag == TYPE_UNION))
            st = &eff_params[param_idx - 1];
        else if (arg_node) {
            TypeInfo *ati = ast_node_get_typeinfo(c, arg_node);
            if (ati && ati->details.record.tag)
                st = zero_cc_find_struct(c, ati->details.record.tag);
        }
        if (st && zc_type_has_ld_member(st)) {
            c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
            c->loc.stack_frame += (int32_t)((arg_struct_sz + 15) & ~(size_t)15);
            int buf_t = zc_alloc_temp(c);
            ir_emit_lea(c, buf_t, BE(c)->fp_reg, -c->loc.stack_frame);
            zc_emit_mem_copy(c, big_src_addr, buf_t, arg_struct_sz);
            zc_convert_ld_members(c, buf_t, st, true);
            big_src_addr = buf_t;
        }
    }
    /* Sprint 527: a MEMORY stack argument keeps its type alignment (LD
     * structs are align-16), or an odd preceding slot shifts it by 8. */
    if (big_mem_arg && c->tgt.isa == ISA_X86_64 && !callee_is_ms_abi) {
        size_t al = 8;
        if (arg_struct_sym) al = arg_struct_sym->type.align;
        else if (param_idx >= 1 && param_idx <= eff_param_count)
            al = eff_params[param_idx - 1].align;
        else if (arg_node) {
            TypeInfo *ati = ast_node_get_typeinfo(c, arg_node);
            if (ati) al = type_align(ati);
        }
        if (al > 8) {
            int slots = (int)(al / 8);
            (*stack_arg_count) = ((*stack_arg_count) + slots - 1) & ~(slots - 1);
            if ((int32_t)al > c->lowering.max_outgoing_align)
                c->lowering.max_outgoing_align = (int32_t)al;
        }
    }
    if (big_struct_ptr_conv || (big_mem_arg && emit_vl_shadow)) {
        lower_call_arg_big_struct_ptr(c, arg_struct_sz, &big_mem_arg, &big_mem_chunks, big_src_addr, &big_struct_ptr_conv, emit_vl_shadow, temp);
    } else if (big_mem_arg && big_mem_range) {
        /* x86-64 range: frame buffer + block copy now; the
         * range entry (is_fp=4) is appended to the all_arg
         * list after the sret region (below). */
        c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
        c->loc.stack_frame += (int32_t)((arg_struct_sz + 7) & ~(size_t)7);
        int buf_t = zc_alloc_temp(c);
        ir_emit_lea(c, buf_t, BE(c)->fp_reg, -c->loc.stack_frame);
        zc_emit_mem_copy(c, big_src_addr, buf_t, arg_struct_sz);
        (*mem_arg_range_off) = c->loc.stack_frame;
        (*mem_arg_range_pos) = (*stack_arg_count);
        (*mem_arg_range_count) = big_mem_chunks;
        (*stack_arg_count) += big_mem_chunks;
        mem_arg_range_done = true;
        (*mem_arg_range_pending) = true;
    } else if (big_mem_arg) {
        /* x86-64 per-chunk memory arg: chunk 0 rides the
         * generic spill below (stack position forced),
         * chunks 1..n-1 the chunk loop; both read from the
         * source address. */
        mem_arg_chunk_src = big_src_addr;
        int val0 = zc_alloc_temp(c);
        ir_emit_deref(c, val0, big_src_addr);
        (*temp) = val0;
    } else if (is_mem_struct) {
        int val0 = zc_alloc_temp(c);
        if (arg_struct_sz < 8) {
            if (arg_struct_sz == 1) ir_emit_load_byte(c, val0, mem_struct_addr);
            else if (arg_struct_sz == 2) ir_emit_load_16(c, val0, mem_struct_addr);
            else if (arg_struct_sz == 4) ir_emit_load_32(c, val0, mem_struct_addr);
            else ir_emit_deref(c, val0, mem_struct_addr);
        } else if (ilp32_vec8) {
            ir_emit_load64(c, val0, mem_struct_addr, 0);
        } else {
            ir_emit_deref(c, val0, mem_struct_addr);
        }
        (*temp) = val0;
    }

    /* GNU 128-bit (lo,hi) integer argument: the ABI unit
     * count is TWO consecutive GP units (low half in the
     * first register, high half in the second; on stack
     * overflow the 16 bytes ride in argument order, low
     * unit at the lower address). Normalize the value to
     * the parameter's width first: a narrow int argument
     * is converted to 128 bits (zero/sign-extended per the
     * ARGUMENT's signedness, C 6.3.1.3); a 128-bit value
     * passed to a 64-bit parameter truncates to the low
     * half. `expr.is_128` says whether `temp` is a
     * GPR128 pair after lower_expr + the conversions
     * above. */
    bool p128 = (eff_param_count > 0 && (param_idx - 1) < eff_param_count &&
                 (eff_params[param_idx - 1].tag == TYPE_INT128 ||
                  eff_params[param_idx - 1].tag == TYPE_UINT128));
    bool t128 = c->expr.is_128;
    c->expr.is_128 = 0;
    /* Sprint 765: unnamed variadic __int128 keeps 128 form; only a known narrower param truncates. */
    bool p128_known = (eff_param_count > 0 && (param_idx - 1) < eff_param_count);
    if (!p128_known && t128) p128 = true;
    if (p128 && !t128) {
        int t128_new = zc_alloc_temp(c);
        bool src_signed = false;
        TypeInfo *ati128 = arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
        if (ati128) {
            int k = ati128->kind;
            src_signed = (k == TYPE_KIND_CHAR || k == TYPE_KIND_SHORT ||
                          k == TYPE_KIND_INT || k == TYPE_KIND_LONG) &&
                         !(ati128->modifiers & TYPE_MOD_UNSIGNED);
        }
        if (c->expr.is_float) {
            (*temp) = zc_emit_fp_to_i128(c, (*temp),
                eff_params[param_idx - 1].tag == TYPE_UINT128);
            c->expr.is_128 = 0;
        } else if (zc_target_is_32bit(c)) { /* address-form: fresh 16-byte slot */
            (*temp) = zc_w32_i128_from_scalar(c, (*temp), c->expr.is_64 != 0, !src_signed);
            c->expr.is_64 = 0; c->expr.is_128 = 0;
        } else { if (src_signed) ir_emit_sext64_128(c, t128_new, (*temp)); else ir_emit_zext64_128(c, t128_new, (*temp)); (*temp) = t128_new; }
        t128 = true;
    } else if (!p128 && t128) {
        int t64 = zc_alloc_temp(c);
        if (zc_target_is_32bit(c)) t64 = zc_w32_i128_trunc64(c, (*temp));
        else ir_emit_trunc128_64(c, t64, (*temp));
        (*temp) = t64;
        if (eff_param_count > 0 && (param_idx - 1) < eff_param_count) {
            zero_cc_emit_int_extend(c, (*temp), &eff_params[param_idx - 1]);
        }
        t128 = false;
    }

    bool p64 = eff_param_count > 0 && (param_idx - 1) < eff_param_count &&
               zc_scalar_i64_pair(c, &eff_params[param_idx - 1]);
    bool t64 = (zc_target_is_32bit(c) && c->expr.is_64);
    c->expr.is_64 = 0;
    if (ilp32_vec8) {
        t64 = true; /* preserve both words through the aligned pair path */
    } else if (p64 && !t64) {
        int t64_new = zc_alloc_temp(c);
        TypeInfo *ati64 = arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
        bool src_signed = ati64 && type_is_integer(ati64) && !type_is_unsigned(ati64);
        if (src_signed) ir_emit_sext32_64(c, t64_new, (*temp));
        else ir_emit_zext32_64(c, t64_new, (*temp));
        (*temp) = t64_new;
        t64 = true;
    } else if (!p64 && t64 && eff_param_count > 0 && (param_idx - 1) < eff_param_count) {
        int t32 = zc_alloc_temp(c);
        ir_emit_trunc64_32(c, t32, (*temp));
        (*temp) = t32;
        zero_cc_emit_int_extend(c, (*temp), &eff_params[param_idx - 1]);
        t64 = false;
    }

    /* SysV x86-64: a 16-byte vector (__m128 & co) is an SSE-class
     * argument: the whole value rides one XMM register (same
     * stream as float/double). The value is copied into a
     * 16-byte frame slot and the call emitters load the register
     * from it (the slot offset carries a width code in bits
     * 24+, see ZC_FPSLOT_*). Falls back to the legacy chunk
     * convention past XMM7 and past the 64-call side table. */
    bool arg_is_vec_xmm = false;
    if (is_mem_struct && (arg_struct_sz == 16 || (arg_struct_sz == 32 && c->tgt.has_avx) ||
                         (arg_struct_sz == 64 && c->tgt.has_avx512f)) && !callee_is_ms_abi &&
        zc_target_traits(c)->pass_large_struct_by_value_on_stack &&
        !(arg_struct_sz >= 32 && is_callee_variadic && param_idx > named_params) &&
        (*fp_stream) < fp_regs_avail && (*fp_arg_idx) < 16) {
        arg_is_vec_xmm = zc_call_arg_vector_class(c, arg_struct_sym, arg_node);
    }
    if (c->tgt.isa == ISA_AARCH32 && arg_is_struct_u && !big_struct_ptr_conv && arg_struct_sz > 4 && arg_struct_sz <= 8) {
        const ZeroCCType *pad_type = eff_param_count > 0 && param_idx >= 1 && param_idx <= eff_param_count
            ? &eff_params[param_idx - 1] : arg_struct_sym ? &arg_struct_sym->type : NULL;
        /* A variadic argument that is not a named object (a call result,
         * say) only has its expression type. */
        TypeInfo *pad_ti = !pad_type && arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
        bool pad_dword = pad_type ? zc_a32_dword_aligned(pad_type)
            : pad_ti && zc_a32_dword_aligned_ti(c, pad_ti);
        zc_a32_align8_composite_pad(c, pad_dword ? 8 : 4,
            gp_regs_avail, gp_stream, int_arg_idx, int_spill_offsets, int_spill_stack_pos, stack_arg_count, a32_unit8);
    }
    if (c->tgt.isa == ISA_RISCV32 && !big_struct_ptr_conv && arg_struct_sz > 4 && arg_struct_sz <= 8)
        zc_rv32_align8_composite_pad(c, arg_is_struct_u, vec_ty && type_is_vector(vec_ty) && !ilp32_vec8, is_callee_variadic && param_idx > named_params, eff_param_count > 0 && param_idx >= 1 && param_idx <= eff_param_count ? &eff_params[param_idx - 1] : arg_struct_sym ? &arg_struct_sym->type : NULL, arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL, gp_regs_avail, gp_stream, int_arg_idx, int_spill_offsets, int_spill_stack_pos, stack_arg_count);
    /* AAPCS32 C.5: no r3/stack split after a VFP overflow; r3 stays unused. */
    if (c->tgt.isa == ISA_AARCH32 && arg_is_struct_u && !big_struct_ptr_conv && arg_struct_sz > 4 &&
        arg_struct_sz <= 8 && *gp_stream == 3 && *stack_arg_count > 0) {
        int dummy = zc_alloc_temp(c);
        ir_emit_mov_imm(c, dummy, 0);
        lower_call_cx_word_slot(c, dummy, gp_regs_avail, gp_stream, int_arg_idx,
                                int_spill_offsets, int_spill_stack_pos, stack_arg_count);
    }
    if (arg_is_vec_xmm) {
        c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
        c->loc.stack_frame += (int32_t)arg_struct_sz;
        int32_t vslot = c->loc.stack_frame;
        /* copy the vector into the frame slot, 8 bytes at a
         * time (slot grows downward: word i is at -(vslot - 8*i)) */
        for (int vw = 0; vw < (int)(arg_struct_sz / 8); vw++) {
            int v_src = mem_struct_addr;
            if (vw > 0) {
                int v_off = zc_alloc_temp(c);
                ir_emit_mov_imm(c, v_off, 8 * vw);
                v_src = zc_alloc_temp(c);
                ir_emit_add(c, v_src, mem_struct_addr, v_off);
            }
            int v_w = zc_alloc_temp(c);
            ir_emit_deref(c, v_w, v_src);
            ir_emit_store(c, v_w, BE(c)->fp_reg, -(vslot - 8 * vw));
        }
        fp_spill_stack_pos[(*fp_arg_idx)] = 255;
        (*fp_stream)++;
        fp_spill_offsets[(*fp_arg_idx)] = vslot |
            ((arg_struct_sz == 64 ? ZC_FPSLOT_V512 :
              arg_struct_sz == 32 ? ZC_FPSLOT_V256 : ZC_FPSLOT_V128) << 24);
        (*fp_arg_idx)++;
    } else if (mem_arg_range_done) {
        /* Sprint 158 x86-64: a range entry (is_fp=4) covers
         * ALL of this arg's chunks - no per-chunk spill. */
    } else if (t128 && !zc_target_is_32bit(c)) {
        if (c->tgt.isa == ISA_AARCH64 || (c->tgt.isa == ISA_RISCV64 && is_callee_variadic && param_idx > named_params)) {
            /* AAPCS64 C.10/C.14 (named too) and unnamed RV64: even GP,
             * or a 16-byte-aligned stack slot. */
            zc_call_align_vararg_pair(c, gp_regs_avail, gp_stream, int_arg_idx,
                                      int_spill_offsets, int_spill_stack_pos, stack_arg_count);
        }
        int hi_temp = zc_alloc_temp(c);
        ir_emit_hi128(c, hi_temp, (*temp));
        bool whole = zc_sysv_record_needs_fit(c, 16, callee_is_ms_abi) && *gp_stream + 2 > gp_regs_avail;
        if (whole) *stack_arg_count = (*stack_arg_count + 1) & ~1; /* 16-byte slot */
        int_spill_stack_pos[(*int_arg_idx)] = zc_call_gp_word(whole, gp_stream, gp_regs_avail, stack_arg_count);
        if ((*int_arg_idx) < IR_CALL_MAX_ARGS) {
            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
            c->loc.stack_frame += 8;
            int_spill_offsets[(*int_arg_idx)] = c->loc.stack_frame;
            ir_emit_store(c, (*temp), BE(c)->fp_reg, -int_spill_offsets[(*int_arg_idx)]);
            (*int_arg_idx)++;
        }
        int_spill_stack_pos[(*int_arg_idx)] = zc_call_gp_word(whole, gp_stream, gp_regs_avail, stack_arg_count);
        if ((*int_arg_idx) < IR_CALL_MAX_ARGS) {
            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
            c->loc.stack_frame += 8;
            int_spill_offsets[(*int_arg_idx)] = c->loc.stack_frame;
            ir_emit_store(c, hi_temp, BE(c)->fp_reg, -int_spill_offsets[(*int_arg_idx)]);
            (*int_arg_idx)++;
        }
    } else if (t64) {
        int lo_temp = zc_alloc_temp(c);
        int hi_temp = zc_alloc_temp(c);
        ir_emit_trunc64_32(c, lo_temp, (*temp));
        ir_emit_hi64(c, hi_temp, (*temp));
        bool rv32_named = c->tgt.isa == ISA_RISCV32 && !(is_callee_variadic && param_idx > named_params);
        int gp = *gp_stream, stack = *stack_arg_count;
        bool a32_fixed = c->tgt.isa == ISA_AARCH32 && p64 && !ilp32_vec8 && !is_callee_variadic;
        const Abi32A32PairRule *rule = ilp32_vec8 && gp_regs_avail == 4 ? a32_unit8 :
            c->tgt.isa == ISA_AARCH32 && is_callee_variadic && !ilp32_vec8 &&
            (!callee_fn || !callee_fn->is_nested) ? abi32_a32_base_pair_rule(ABI32_INT64) : NULL;
        ZcScalarPair pair;
        if (rule) {
            Abi32A32Pair p = abi32_a32_take_base_pair(rule, &gp, &stack, NULL);
            pair = (ZcScalarPair){p.gpr, p.gpr >= 0 ? rule->words : 0, p.stack};
        } else {
            pair = zc_scalar_arg32_pair(c, rv32_named, a32_fixed ? 4 : gp_regs_avail, &gp, &stack);
        }
        bool pad = pair.gpr > *gp_stream;
        if (pad) (*gp_stream)++;
        if (!pair.gpr_words && !rv32_named) *gp_stream = gp;
        if (pair.stack >= 0) *stack_arg_count = pair.stack;
        /* Emit the alignment hole as an explicit dummy register argument. */
        for (int w = pad ? -1 : 0; w < 2; w++) {
            int word = w > 0 ? hi_temp : lo_temp;
            if (w < 0) {
                word = zc_alloc_temp(c);
                ir_emit_mov_imm(c, word, 0);
            }
            bool in_reg = w < pair.gpr_words;
            int_spill_stack_pos[*int_arg_idx] = in_reg ? 255 : (uint8_t)((*stack_arg_count)++);
            if (in_reg && w >= 0) (*gp_stream)++;
            if (*int_arg_idx < IR_CALL_MAX_ARGS) {
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += 8;
                int_spill_offsets[*int_arg_idx] = c->loc.stack_frame;
                ir_emit_store(c, word, BE(c)->fp_reg, -int_spill_offsets[*int_arg_idx]);
                (*int_arg_idx)++;
            }
        }
    } else if (arg_is_struct_u && !big_mem_arg && zc_sse8_arg(c, ast_node_get_typeinfo(c, arg_node), arg_struct_sz, callee_is_ms_abi)) {
        zc_sse8_arg_spill(c, *temp, is_mem_struct ? mem_struct_addr : (int)TEMP_NONE, fp_arg_idx, fp_stream, fp_regs_avail, stack_arg_count, fp_spill_offsets, fp_spill_stack_pos);
    } else if (arg_is_struct_u && !big_mem_arg && arg_struct_sz > 8 && arg_struct_sz <= 16 &&
               zc_sysv_call_fp_unit(c, ast_node_get_typeinfo(c, arg_node), arg_struct_sym,
                                    is_mem_struct ? mem_struct_addr : (int)TEMP_NONE, 0,
                                    fp_arg_idx, fp_stream, fp_regs_avail, stack_arg_count,
                                    fp_spill_offsets, fp_spill_stack_pos)) {
        /* Sprint 158: an SSE-class first unit travels in the FP stream. */
    } else {
        /* SysV memory arguments occupy a stack slot without using a GP register. */
        int_spill_stack_pos[(*int_arg_idx)] = (big_mem_arg || vec8_stack) ? (uint8_t)((*stack_arg_count)++)
                 : ((*gp_stream) < gp_regs_avail) ? 255 : (uint8_t)((*stack_arg_count)++);
        if (!big_mem_arg && !vec8_stack) (*gp_stream)++;
        if ((*int_arg_idx) < IR_CALL_MAX_ARGS) {
            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
            c->loc.stack_frame += 8;
            int_spill_offsets[(*int_arg_idx)] = c->loc.stack_frame;
            ir_emit_store(c, (*temp), BE(c)->fp_reg, -int_spill_offsets[(*int_arg_idx)]);
            (*int_arg_idx)++;
        }
    }
    /* Spill the remaining aggregate words, sourcing them from the local,
     * the address-form expression, VREG_2, or the SysV memory copy. */
    /* A variadic ILP32 vec8 already emitted both words through the pair path. */
    if ((arg_struct_sz > 8 || (zc_target_is_32bit(c) && arg_is_struct_u && arg_struct_sz > 4) ||
         (c->tgt.isa == ISA_RISCV32 && !ilp32_vec8 && arg_struct_sz == 8 && vec_ty && type_is_vector(vec_ty))) &&
        !big_struct_ptr_conv && !mem_arg_range_done && !arg_is_vec_xmm) {
        lower_call_arg_struct_tail(c, arg_is_struct_u, arg_node, arg_struct_sym, arg_struct_sz, big_mem_arg, big_mem_chunks, fp_arg_idx, fp_regs_avail, fp_spill_offsets, fp_spill_stack_pos, fp_stream, gp_regs_avail, gp_stream, int_arg_idx, int_spill_offsets, int_spill_stack_pos, is_mem_struct, mem_arg_chunk_src, mem_struct_addr, stack_arg_count);
    }
}

int lower_expr_call(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
        /* Function call - handle float args directly in machine code, int args via IR.
         * The callee may be an identifier (direct call, or indirect through a
         * named function pointer) or a general expression (a[i](), p->cb(),
         * (t.fn)(), ...): any non-identifier callee lowers to an indirect
         * call through the evaluated pointer value. */
        ZeroCCASTNode *callee = zero_cc_ast_get(arena, node->left);
        while (callee && (callee->tag == NODE_UNOP && (callee->aux.op == TK_AMP || callee->aux.op == TK_STAR))) {
            ZeroCCASTNode *inner = zero_cc_ast_get(arena, callee->left);
            if (!inner) break;
            callee = inner;
        }
        bool callee_is_ident = (callee && callee->tag == NODE_IDENT);
        const char *name = callee_is_ident ? callee->s.str : NULL;
        /* Directly-lowered GCC/Clang builtins, intrinsics, and atomics */
        if (callee_is_ident && name) {
            int builtin_temp = 0;
            if (lower_expr_builtin(c, arena, node, name, &builtin_temp)) {
                return builtin_temp;
            }
        }

        name = lower_call_builtin_alias(c, arena, node, name);

        /* Collect argument temps for both integer and FP args */
            ASTRef arg = node->right;
            int all_arg_temps[IR_CALL_MAX_ARGS];
            int all_arg_is_fp[IR_CALL_MAX_ARGS];
            int all_arg_count = 0;
            int32_t int_spill_offsets[IR_CALL_MAX_ARGS];
            int32_t fp_spill_offsets[IR_CALL_MAX_ARGS];
            uint8_t int_spill_stack_pos[IR_CALL_MAX_ARGS];
            uint8_t fp_spill_stack_pos[IR_CALL_MAX_ARGS];
            int int_arg_idx = 0;
            int fp_arg_idx = 0;
            int param_idx = 0;  /* declaration-order index into callee param_types */

            ZeroCCFunction *callee_fn = callee_is_ident ? zero_cc_resolve_callee(c, name) : NULL;
            ZeroCCSym *callee_sym = (callee_is_ident && !callee_fn) ? zero_cc_find_local(c, name) : NULL;
            /* Indirect call cases: (a) the callee is a local/global
             * function-pointer variable, so the callee is the pointer
             * VALUE stored there; (b) the callee is a general expression
             * (a[i](), p->cb(), ...) - its lowered value IS the function
             * pointer to call through. */
            ZeroCCGlobalVar *callee_gv = (callee_is_ident && !callee_fn && !callee_sym) ? find_global_var(c, name) : NULL;
            if (!callee_gv && callee_is_ident && !callee_fn && !callee_sym && c->lto_mode && c->lto_ctx) {
                callee_gv = zero_cc_lto_find_global(c->lto_ctx, name);
            }

            /* Devirtualize direct function-identifier arguments passed to
             * inlined higher-order functions (Sprint 225). Local and
             * global function-pointer variables are NOT devirtualized
             * here because AST-order lowering is control-flow
             * insensitive and mutable globals can be overwritten. */
            const char *devirt_target = NULL;
            if (!callee_fn && callee_is_ident && c->lowering.inlining.active_depth > 0) {
                for (int p = 0; p < c->lowering.inlining.param_count; p++) {
                    if (c->lowering.inlining.param_names[p] &&
                        strcmp(name, c->lowering.inlining.param_names[p]) == 0 &&
                        c->lowering.inlining.param_fn_target[p] &&
                        c->lowering.inlining.param_fn_target[p][0]) {
                        devirt_target = c->lowering.inlining.param_fn_target[p];
                        break;
                    }
                }
            }

            if (devirt_target) {
                ZeroCCFunction *dfn = zc_named_function(c, devirt_target);
                if (dfn) callee_fn = dfn;
                name = devirt_target;
                callee_sym = NULL;
                callee_gv = NULL;
            }
            /* An inlined body may call through its own function-pointer
             * parameter by name (`fun(depth)` inside an inlined
             * `g(int (*fun)(int))`): in the caller's scope `fun` is
             * neither a function nor a local, so without this check the
             * call would be emitted as a DIRECT call to a symbol named
             * `fun` (c-torture execute/pr42231, O2 inlining). */
            bool callee_is_inlined_fnptr = false;
            if (callee_is_ident && !callee_fn && c->lowering.inlining.active_depth > 0) {
                for (int p = 0; p < c->lowering.inlining.param_count; p++) {
                    if (c->lowering.inlining.param_names[p] &&
                        c->lowering.inlining.param_is_func_ptr[p] &&
                        strcmp(name, c->lowering.inlining.param_names[p]) == 0) {
                        callee_is_inlined_fnptr = true;
                        break;
                    }
                }
            }
            /* Sprint 740: extern OBJECT (function-pointer variable)
             * registers in the function table with is_object; calling
             * through it is indirect, not a call to its address. */
            bool callee_is_extern_object = callee_fn && callee_fn->is_object;
            if (callee_is_extern_object) { if (!callee_gv) callee_gv = find_global_var(c, name); callee_fn = NULL; }
            /* Sprint 1043: fn-typedef ptr globals need the predicate, not the raw flag. */
            bool is_indirect_call = !callee_is_ident || (callee_fn == NULL &&
                (callee_sym != NULL || (callee_gv != NULL && zero_cc_type_is_func_ptr(&callee_gv->type)) || callee_is_inlined_fnptr || callee_is_extern_object));

            /* Register genuinely-called externs (mapped __builtin_*
             * routines like memcpy/memset/abort/exit, implicit-declaration
             * calls) as external functions so AOT codegen emits a
             * symbol-table entry and a PLT relocation for them. Without
             * this, e.g. __builtin_memcpy() lowers to a `call`
             * relocation whose target symbol is missing from the ELF
             * symbol table, so the system linker leaves `call +0` and
             * the binary segfaults at runtime (Chunk M2 root cause).
             * Runs only for direct calls to names with no known
             * function/local/global entry, so function-pointer
             * variables are never registered as externs.
             * __zerocc_* intrinsics and unmapped __builtin_* names are
             * excluded: the semantic analyzer treats them as implicitly
             * declared functions, and a phantom external entry would
             * pollute later functions' global scope (c-torture
             * compile/fold-popcount-1.c). */
            if (!is_indirect_call && name &&
                c->syms.function_count < ZERO_CC_MAX_FUNCTIONS &&
                !zero_cc_find_function(c, name) &&
                strncmp(name, "__zerocc_", 9) != 0 &&
                strncmp(name, "__builtin_", 10) != 0) {
                ZeroCCFunction *fn = &c->syms.functions[c->syms.function_count++];
                memset(fn, 0, sizeof(*fn));
                snprintf(fn->name, sizeof(fn->name), "%s", name);
                fn->text_offset = 0;
                /* return type is unused for external prototypes without an
                 * inline body; zero-initialized to TYPE_VOID by memset above. */
                fn->returns_struct = false;
                fn->ret_struct_sz = 0;
                fn->is_prototype = true;
                fn->has_prototype = false;
                fn->is_external = true;
                fn->is_variadic = (strcmp(name, "printf") == 0 ||
                                   strcmp(name, "fprintf") == 0 ||
                                   strcmp(name, "sprintf") == 0 ||
                                   strcmp(name, "snprintf") == 0);
                fn->noreturn = (strcmp(name, "abort") == 0 ||
                                strcmp(name, "exit") == 0);
                fn->is_inline = false;
                fn->is_static = false;
                fn->can_inline = false;
                fn->inline_body = AST_NULL;
                fn->ast_arena = NULL;
                fn->param_count = 0;
                fn->param_names = NULL;
                fn->param_types = NULL;
                fn->sret_stack_offset = 0;
            }

            /* Pure LTO constant-return call folding */
            if (callee_fn && callee_fn->lto_is_const_ret && c->lto_mode && zc_func_binds_locally(c, callee_fn) &&
                zc_lto_is_scalar_int_type(c, &callee_fn->return_type) &&
                zero_cc_lto_args_are_pure(arena, node->right)) {
                int const_ret_temp = zc_alloc_temp(c);
                ir_emit_mov_imm(c, const_ret_temp, callee_fn->lto_const_ret_val);
                c->expr.is_float = 0;
                c->expr.is_128 = 0;
                c->expr.is_64 = 0;
                return const_ret_temp;
            }

            /* Small Function Inlining: Expand candidate body directly at call site */
            int inline_call_temp = 0;
            if (lower_call_try_inline(c, arena, node, callee_fn, &inline_call_temp)) return inline_call_temp;

            /* Sprint 217 & Sprint 267: IPCP and function cloning (see lower_call_specialize). */
            lower_call_specialize(c, arena, node, &callee_fn, &name);
            if (callee_fn) callee_fn->call_count++;

            /* Determine return type of the call */
            ZeroCCType call_ret_type;
            memset(&call_ret_type, 0, sizeof(call_ret_type));
            if (callee_fn && !(callee_fn->is_external && !callee_fn->has_prototype)) {
                call_ret_type = callee_fn->return_type;
            } else if (callee_sym && callee_sym->type.tag == TYPE_PTR && callee_sym->type.base) {
                call_ret_type = *callee_sym->type.base;
            } else if (callee_gv && callee_gv->type.tag == TYPE_PTR && callee_gv->type.base) {
                call_ret_type = *callee_gv->type.base;
            } else {
                /* General-expression callee (p->f(), arr[i].g(), ...):
                 * derive the signature from the callee's own type when
                 * it is (a pointer to) a function - without this the
                 * return type defaults to int and an FP return is read
                 * from RAX instead of XMM0 (c-torture execute/ieee/
                 * fp-cmp-8: `tests[j].pos(x, y, 1.0, 2.0)` passed as an
                 * argument to printf). */
                TypeInfo *c_ti = ast_node_get_typeinfo(c, zero_cc_ast_get(arena, node->left));
                if (c_ti && c_ti->kind == TYPE_KIND_POINTER &&
                    c_ti->details.pointer.base &&
                    c_ti->details.pointer.base->kind == TYPE_KIND_FUNCTION) {
                    call_ret_type = typeinfo_to_zero_cc_type(
                        c_ti->details.pointer.base->details.function.ret);
                } else if (c_ti && c_ti->kind == TYPE_KIND_FUNCTION) {
                    call_ret_type = typeinfo_to_zero_cc_type(c_ti->details.function.ret);
                } else {
                    TypeInfo *ret_ti = ast_node_get_typeinfo(c, node);
                    if (ret_ti) {
                        call_ret_type = typeinfo_to_zero_cc_type(ret_ti);
                    }
                }
                zc_restore_record_members(c, &call_ret_type);
            }

            /* Spill indirect callee pointer if needed */
            int32_t indirect_callee_spill_off = 0;
            if (is_indirect_call) {
                int callee_ptr_temp = lower_expr(c, arena, node->left);
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += 8;
                indirect_callee_spill_off = c->loc.stack_frame;
                ir_emit_store(c, callee_ptr_temp, BE(c)->fp_reg, -indirect_callee_spill_off);
            }

            /* ABI stream positions: integer arg slots and FP arg slots are
             * each consumed in argument order; a hidden sret pointer takes
             * the first integer slot on x86-64/RISC-V (dedicated x8 on
             * AArch64). Args beyond the register slots go to the call
             * stack in argument order - stack_pos records that position
             * (255 = register arg). */
            /* Effective parameter types driving the int<->FP conversions
             * below. For a direct callee that is its ZeroCCType params;
             * for an INDIRECT call it must be the pointee's declared
             * signature - the ABI follows the function pointer's
             * parameter types, not the argument expression's current value
             * class. Without this, `int (*f)(double, int); f(33, 11);`
             * passes 33 in EDI instead of converting it to a double in
             * XMM0 (c-torture execute/930702-1). */
            ZeroCCType eff_params[IR_CALL_MAX_ARGS];
            /* Single source of truth for the call's argument layout (Sprint 121,
             * prototype unification): the function table when the resolved
             * callee declares a prototype, else the callee expression's pointee
             * TypeInfo. */
            int eff_param_count = zero_cc_effective_call_params(c, callee_fn,
                                    zero_cc_ast_get(arena, node->left), eff_params, IR_CALL_MAX_ARGS);
            bool builtin_x87_ret = false;
            bool builtin_quad_ret = false; /* __builtin_<fn>l: long double in ST0 */
            /* __builtin_<fn> libm aliases are lowered as calls with no
             * prototype in scope. Without real parameter types an argument
             * is default-promoted (a float reaches sinf as a double bit
             * pattern, an int reaches sin in an integer register, a long
             * double reaches sinl as a double). */
            if (eff_param_count == 0 && callee_is_ident && callee &&
                strncmp(callee->s.str, "__builtin_", 10) == 0 && name &&
                strcmp(name, callee->s.str + 10) == 0) {
                eff_param_count = lower_call_libm_params(c, name, eff_params,
                                                         &builtin_x87_ret, &builtin_quad_ret);
            }
            int gp_stream = 0, fp_stream = 0, stack_arg_count = 0;
            /* Sprint 585: aarch32 plain named float/double arguments are
             * placed by abi32_assign over the whole FP sequence (s0..s15
             * back-fill, then the shared caller-stack word stream), not
             * by the internal 8-slot FP window - the 9th float belongs
             * in s8, the 10th in s9, and only a full lane file stacks.
             * Any FP-stream competitor in the signature (complex,
             * vector, half, bf16, float128, decimal) or a nested callee
             * keeps the legacy placement both sides already agree on. */
            /* Sprint 1635: marshal under the callee PCS; nested calls save/restore. */
            int saved_a32_pcs = c->lowering.a32_pcs; int callee_a32_pcs = zc_callee_a32_pcs(c, callee_fn, callee_sym, callee_gv, callee); c->lowering.a32_pcs = callee_a32_pcs;
            if (callee_a32_pcs == 2 && ((callee_fn && callee_fn->is_variadic) || zc_sig_abi_variadic(zc_call_pointee_typeinfo(c, zero_cc_ast_get(arena, node->left))))) { diag_report_error_at_token(c, "variadic functions must use the base AAPCS variant"); c->diag.had_error = 1; }
            bool a32_fp_plain = zc_vfp_arg_abi(c) && !zc_a32_base_pcs(c, false) && eff_param_count > 0;
            uint32_t a32_fp_used = 0;
            int a32_fp_table_expect = 0;
            if (a32_fp_plain) {
                for (int pi = 0; pi < eff_param_count; pi++) {
                    const ZeroCCType *pt = &eff_params[pi];
                    if (zero_cc_type_is_complex(pt) || zero_cc_type_is_vector(pt) ||
                        pt->is_float128 || pt->is_decimal ||
                        zc_half_fp_abi(c, pt) || zc_bf16_fp_abi(c, pt)) {
                        a32_fp_plain = false; break;
                    }
                }
            }
            /* Sprint 158: pending x86-64 memory-arg RANGE entry (a >16B
             * struct arg larger than ABI_MAX_INLINE_MEM_CHUNKS chunks) -
             * the frame-buffer offset and stack position recorded in the
             * arg loop, appended to the all_arg list after the sret
             * buffer allocation (below the loop). */
            int mem_arg_range_off = 0;
            int mem_arg_range_pos = 0;
            int mem_arg_range_count = 0;
            bool mem_arg_range_pending = false;
            bool callee_is_ms_abi = false;
            if (c->tgt.isa == ISA_X86_64) {
                if (c->is_win64_abi) callee_is_ms_abi = true;
                if (callee_fn) {
                    if (callee_fn->is_ms_abi) callee_is_ms_abi = true;
                }
                if (!callee_is_ms_abi && callee_sym) {
                    if (callee_sym->type.fn_is_ms_abi) callee_is_ms_abi = true;
                    if (callee_sym->type.base && callee_sym->type.base->fn_is_ms_abi) callee_is_ms_abi = true;
                }
                if (!callee_is_ms_abi && callee_gv) {
                    if (callee_gv->type.fn_is_ms_abi) callee_is_ms_abi = true;
                    if (callee_gv->type.base && callee_gv->type.base->fn_is_ms_abi) callee_is_ms_abi = true;
                }
                if (!callee_is_ms_abi && callee) {
                    TypeInfo *cti = ast_node_get_typeinfo(c, callee);
                    if (cti && cti->kind == TYPE_KIND_POINTER && cti->details.pointer.base &&
                        cti->details.pointer.base->kind == TYPE_KIND_FUNCTION) {
                        if (cti->details.pointer.base->details.function.is_ms_abi) callee_is_ms_abi = true;
                    } else if (cti && cti->kind == TYPE_KIND_FUNCTION) {
                        if (cti->details.function.is_ms_abi) callee_is_ms_abi = true;
                    }
                }
            }
            const TypeInfo *vsig /* Sprint 830: variadic HFA return is sret */ = zc_call_pointee_typeinfo(c, zero_cc_ast_get(arena, node->left));
            if (c->tgt.isa == ISA_AARCH32 && call_ret_type.tag == TYPE_UNION && call_ret_type.size == 8) zero_cc_reattach_struct_members(c, &call_ret_type);
            bool ret_variadic = (callee_fn && callee_fn->is_variadic) || zc_sig_abi_variadic(vsig);
            int gp_regs_avail = zc_call_conv(c, callee_is_ms_abi)->int_arg_reg_count;
            int fp_regs_avail = zc_call_conv(c, callee_is_ms_abi)->fp_arg_reg_count;
            ZcGroupResult group_result = zc_group_decl_result(c, &call_ret_type, callee_is_ms_abi, ret_variadic);
            bool callee_uses_sret = group_result.indirect;
            gp_stream = (int)group_result.reserved_gp;
            bool chain_call = !is_indirect_call && callee_fn && callee_fn->has_variadic_chain;
            /* A capturing nested callee's hidden params (by-reference
             * captures and nonlocal-goto pairs) take GP slots ahead of the
             * user args, so the user args' register/stack split starts
             * after them. */
            if (callee_is_ident &&
                callee_fn && callee_fn->is_nested && !chain_call) {
                for (size_t hci = 0; hci < callee_fn->nested_captured_count; hci++) {
                    bool hbyref = callee_fn->nested_capture_byref && callee_fn->nested_capture_byref[hci];
                    bool hfp = callee_fn->nested_capture_types &&
                               (callee_fn->nested_capture_types[hci].tag == TYPE_FLOAT ||
                                callee_fn->nested_capture_types[hci].tag == TYPE_DOUBLE);
                    if (hbyref || !hfp) { if (gp_stream >= gp_regs_avail) stack_arg_count++; gp_stream++; }
                    else fp_stream++;
                }
                gp_stream += 2 * callee_fn->goto_pair_count;
            }
            int ms_slot = callee_uses_sret ? 1 : 0;

            bool rv32_fixed_nested = c->tgt.isa == ISA_RISCV32 && callee_fn &&
                                     callee_fn->is_nested && zc_rv32_nested_forwards(callee_fn);
            bool is_callee_variadic = (callee_fn && callee_fn->is_variadic) ||
                (name && (strcmp(name, "printf") == 0 || strcmp(name, "sprintf") == 0 ||
                          strcmp(name, "snprintf") == 0 || strcmp(name, "fprintf") == 0));
            /* Only direct declarations without a body use the external x87 ABI. */
            bool callee_is_external = !is_indirect_call &&
                (!callee_fn || callee_fn->is_prototype);
            bool runtime_mulxc3_uses_internal_abi = c->zerocc_rt_linked &&
                name && strcmp(name, "__mulxc3") == 0;
            bool callee_uses_x87_long_double_abi =
                c->tgt.isa == ISA_X86_64 && !callee_is_ms_abi &&
                callee_is_external && !runtime_mulxc3_uses_internal_abi;
            int named_params = callee_fn ? (int)callee_fn->param_count :
                (name && strcmp(name, "printf") == 0 ? 1 :
                 (name && (strcmp(name, "sprintf") == 0 || strcmp(name, "fprintf") == 0) ? 2 :
                  (name && strcmp(name, "snprintf") == 0 ? 3 : 0)));
            /* Sprint 813: nested param_count leads with hidden capture/goto
             * params; user args count from the first source parameter. */
            if (callee_fn && callee_fn->is_nested) {
                named_params -= (int)callee_fn->nested_captured_count + 2 * callee_fn->goto_pair_count;
                if (named_params < 0) named_params = 0;
            }

            /* Sprint 737: RISC-V32 indirect variadic calls need the
             * pointee signature too - without it the tail marshalled
             * as named arguments and va_arg read the wrong stream. */
            const TypeInfo *abi_sig = (c->tgt.isa == ISA_AARCH32 ||
                                      ((c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) &&
                                       is_indirect_call && !callee_fn))
                ? zc_call_pointee_typeinfo(c, zero_cc_ast_get(arena, node->left)) : NULL;
            bool abi_sig_variadic = zc_sig_abi_variadic(abi_sig);
            if ((c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32 ||
                 c->tgt.isa == ISA_AARCH32) && abi_sig_variadic) {
                is_callee_variadic = true;
                named_params = eff_param_count;
            }
            /* Only indirect calls need this fallback. Direct builtin types
             * can look variadic even when their libc entry takes a float. */
            if (c->tgt.isa == ISA_AARCH64 && is_indirect_call && !callee_fn &&
                zc_sig_abi_variadic(vsig)) {
                is_callee_variadic = true;
                named_params = (int)vsig->details.function.param_cnt;
            }
            if (eff_param_count == 0 && !is_callee_variadic && !abi_sig_variadic && !(callee_fn && callee_fn->is_nested)) eff_param_count = zc_a32_unproto_params(c, arena, arg, eff_params, IR_CALL_MAX_ARGS);
            bool a32_group_mode = zc_group_uses_a32_vfp(c, eff_params, (size_t)eff_param_count, is_callee_variadic || abi_sig_variadic) &&
                (!(callee_fn && callee_fn->is_nested) || zc_group_uses_a32_vfp(c, callee_fn->param_types, callee_fn->param_count, false));
            /* Sprint 1612: Apple arm64 passes every variadic argument
             * on the stack. Exhausting both register streams at the
             * variadic boundary makes the existing spill machinery
             * assign stack slots to the tail in argument order, after
             * any named stack arguments; named arguments keep the
             * ordinary AAPCS64 register placement. Nested variadic
             * callees keep the internal chain ABI. */
            bool darwin_a64_variadic = c->tgt.isa == ISA_AARCH64 &&
                c->tgt.is_darwin && is_callee_variadic && !chain_call &&
                !(callee_fn && callee_fn->is_nested);
            while (arg != AST_NULL) {
                ZeroCCASTNode *arg_node = zero_cc_ast_get(arena, arg);
                if (darwin_a64_variadic && param_idx == named_params) {
                    if (gp_stream < gp_regs_avail) gp_stream = gp_regs_avail;
                    if (fp_stream < fp_regs_avail) fp_stream = fp_regs_avail;
                }
                if (int_arg_idx + fp_arg_idx >= IR_CALL_MAX_ARGS &&
                    arg_node &&
                    (arg_node->tag == NODE_INT || arg_node->tag == NODE_FLOAT ||
                     arg_node->tag == NODE_IDENT || arg_node->tag == NODE_STRING)) {
                    param_idx++;
                    arg = arg_node->next;
                    continue;
                }
                ZcHfaUse hfa_use = (darwin_a64_variadic && param_idx >= named_params)
                    ? ZC_HFA_NO_USE
                    : zc_hfa_call_use(c, callee_fn, is_callee_variadic, param_idx < named_params);
                const TypeInfo *hfa_type = arg_node && hfa_use != ZC_HFA_NO_USE ? ast_node_get_typeinfo(c, arg_node) : NULL;
                ZcHfaLayout layout = zc_hfa_layout_ti(c, hfa_type, hfa_use);
                int hfa = zc_try_call_fp_record(c, arena, arg, arg_node, layout,
                    &fp_arg_idx, &fp_stream, fp_regs_avail, fp_spill_offsets, fp_spill_stack_pos,
                    &int_arg_idx, int_spill_offsets, int_spill_stack_pos, &stack_arg_count, gp_regs_avail, &gp_stream);
                c->lowering.a32_pcs = callee_a32_pcs; if (hfa < 0) { c->lowering.a32_pcs = saved_a32_pcs; return TEMP_NONE; }
                if (hfa) { param_idx++; arg = arg_node->next; continue; }
                const ZeroCCType *formal = param_idx < eff_param_count ? &eff_params[param_idx] : NULL;
                const TypeInfo *arg_ti = zc_ext80_exp_typeof(c, arena, arg);
                bool ext80_slot = zc_zt_is_ext80(c, formal) || (!formal && zc_ext80_exp_type(c, arg_ti));
                bool ext80_complex = zc_zt_is_ext80_complex(c, formal) || (!formal && zc_ti_is_ext80_complex(c, arg_ti));
                if (ext80_slot || ext80_complex) {
                    zc_ext80_spill_call_arg(c, arena, arg, ext80_complex, callee_is_ms_abi,
                        &ms_slot, &int_arg_idx, &stack_arg_count, int_spill_stack_pos, int_spill_offsets);
                    param_idx++;
                    arg = arg_node ? arg_node->next : AST_NULL;
                    continue;
                }
                int temp = (a32_group_mode && param_idx < eff_param_count)
                    ? zc_a32_group_local_arg_addr(c, arena, arg, &eff_params[param_idx]) : TEMP_NONE;
                if (temp == (int)TEMP_NONE) { c->lowering.a32_pcs = saved_a32_pcs; temp = lower_expr(c, arena, arg); }
                c->lowering.a32_pcs = callee_a32_pcs;
                if (formal && !formal->is_complex && !formal->is_decimal &&
                    !zc_zt_is_quad(c, formal) && zc_ext80_exp_type(c, arg_ti))
                    temp = zc_ext80_exp_to_zt(c, temp, formal);
                bool abi_float_arg = false; /* Sprint 115m: set below */
                bool arg_is_long_double = false; /* long double args ride the stack as 80-bit extended */
                /* Named types guide half/bfloat ABI slots; neither promotes in a variadic tail. */
                bool arg_is_half_fp = false;
                bool arg_is_bf16_fp = false;
                bool half_bits_ready = false;
                /* _Float32 in an unnamed (variadic) slot is NOT
                 * default-promoted to double (C23; gcc passes it as a
                 * float in the FP stream, like _Float16). The flag rides
                 * the argument's own type; named _Float32 parameters are
                 * plain float parameters and need nothing special. */
                bool arg_is_f32_va = false;
                if (!callee_is_ms_abi) {
                    if (eff_param_count > 0 && param_idx < eff_param_count) {
                        arg_is_half_fp = zc_half_fp_abi(c, &eff_params[param_idx]);
                        arg_is_bf16_fp = zc_bf16_fp_abi(c, &eff_params[param_idx]);
                    } else {
                        TypeInfo *hati = arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
                        arg_is_half_fp = zc_isa_has_half_fp_abi(c) && hati &&
                                         hati->is_half && hati->kind == TYPE_KIND_SHORT;
                        arg_is_bf16_fp = zc_isa_has_half_fp_abi(c) && hati &&
                                         hati->is_bf16 && hati->kind == TYPE_KIND_SHORT;
                        arg_is_f32_va = hati && hati->is_float32 &&
                                        hati->kind == TYPE_KIND_FLOAT;
                    }
                }
                unsigned a64_short_vec = 0;
                if (c->tgt.isa == ISA_AARCH64 && !is_callee_variadic && !abi_sig_variadic &&
                    !(callee_fn && callee_fn->is_nested)) {
                    TypeInfo *vti = arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
                    a64_short_vec = formal ? zc_short_vector_layout(c, formal, false).bytes :
                                             zc_a64_fixed_short_vector_arg(c, NULL, vti);
                }
                bool arg_is_wide_fp = false; /* __float128 takes 2 FP slots */
                bool arg_is_f128 = false; /* quad-model __float128 arg: address-form, 2 FP slots */
                if (!callee_is_ms_abi && zc_nested_quad_abi(c, callee_fn) && zc_f128_active(c)) {
                    if (eff_param_count > 0 && param_idx < eff_param_count) {
                        arg_is_f128 = zc_zt_is_quad(c, &eff_params[param_idx]);
                    } else {
                        TypeInfo *qati = arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
                        arg_is_f128 = zc_ti_is_quad(c, qati);
                    }
                }
                int arg_dec_width = 0; /* decimal parameter width, if any */
                bool arg_is_dec128 = false; /* _Decimal128 arg: address-form, one FP slot (V128 marshalling, like __float128) */
                bool arg_is_dec32_fp = false; /* _Decimal32 arg: BID pattern in the FP stream (like _Float16) */
                if (!callee_is_ms_abi && !(callee_fn && callee_fn->is_nested) && zc_dec_active(c)) {
                    if (eff_param_count > 0 && param_idx < eff_param_count) {
                        arg_dec_width = zc_dec_width_zt(&eff_params[param_idx]);
                    } else {
                        /* Unnamed (variadic) slot: the argument's own
                         * type governs; decimal types are not promoted. */
                        TypeInfo *dati = arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
                        if (dati && dati->is_decimal) arg_dec_width = dati->dec_width;
                    }
                    arg_is_dec128 = (arg_dec_width == 128);
                    arg_is_dec32_fp = (arg_dec_width == 32);
                }
                if (eff_param_count > 0 && param_idx < eff_param_count) {
                    const ZeroCCType *pt = &eff_params[param_idx];
                    bool param_is_fp = (pt->tag == TYPE_FLOAT || pt->tag == TYPE_DOUBLE);
                    bool arg_is_wide_fp_local = pt->is_float128 || (zc_long_double_is_binary128(c) && pt->is_long_double); /* __float128 takes 2 FP slots */
                    arg_is_long_double = pt->is_long_double;
                    /* Sprint 115m: a NON-variadic `float` parameter must be
                     * marshalled as a real 32-bit float in the low half of
                     * the FP register (the SysV float ABI). ZeroCC keeps
                     * scalar floats as doubles in registers, so the spill
                     * below must NARROW (vstoress) instead of storing the
                     * model double (fstore) - otherwise glibc sinf(1.0F)
                     * reads a double bit pattern as a float. Variadic floats
                     * are default-promoted to double and stay fstore. */
                    abi_float_arg = (pt->tag == TYPE_FLOAT);
                    bool arg_src_is_f128 = false;
                    if (zc_f128_active(c)) {
                        TypeInfo *sati = arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
                        arg_src_is_f128 = zc_ti_is_quad(c, sati);
                    }
                    int arg_src_dec_width = 0;
                    if (zc_dec_active(c)) {
                        TypeInfo *sati = arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
                        arg_src_dec_width = zc_dec_width_ti(sati);
                    }
                    if (a64_short_vec || arg_is_f128 || arg_is_dec128) {
                        /* Address-form argument: skip the scalar conversion
                         * chain (it would cvtsi2sd/cvttsd2si the
                         * address-form object); the temp converts to an
                         * address-form quad object after this block. */
                    } else if (arg_dec_width) {
                        /* Decimal parameter: skip the scalar conversion
                         * chain; the temp converts to the parameter's
                         * decimal width after this block. */
                    } else if (arg_src_dec_width) {
                        /* Decimal source, non-decimal parameter: convert
                         * the BID value to the parameter type's form. */
                        temp = zc_dec_to_value_zt(c, temp, arg_src_dec_width, pt);
                    } else if (arg_src_is_f128) {
                        /* Quad source, non-quad parameter: convert the
                         * address-form object to the parameter type's
                         * value form; marshalling below then treats it
                         * like any scalar argument. */
                        temp = zc_f128_convert_from_zt(c, temp, pt);
                    } else if (pt->is_complex) {
                        /* complex argument: temp is the object's address; marshaling below. */
                    } else if (arg_node && ast_node_get_typeinfo(c, arg_node) &&
                               ast_node_get_typeinfo(c, arg_node)->kind == TYPE_KIND_COMPLEX) {
                        /* Complex source, scalar param: extraction below, except Win64. */
                        if (callee_is_ms_abi) temp = zc_complex_to_scalar(c, temp, ast_node_get_typeinfo(c, arg_node), param_is_fp, pt->tag == TYPE_BOOL, pt->size, zero_cc_type_is_unsigned(pt));
                    } else if (pt->is_half && pt->size == 2) {
                        /* _Float16 parameter: reduce the value to its
                         * binary16 bits (the register class is decided
                         * below: XMM on x86-64 System V, GPR elsewhere). */
                        if (!c->expr.is_float) {
                            int fconv = zc_alloc_temp(c);
                            ir_emit_cvtsi2sd(c, (uint32_t)fconv, (uint32_t)temp);
                            temp = fconv;
                        }
                        temp = zc_call_half_bits(c, temp, a32_group_mode);
                        c->expr.is_float = 0;
                        half_bits_ready = true;
                    } else if (pt->is_bf16 && pt->size == 2) {
                        /* __bf16 parameter: reduce the value to its
                         * bfloat16 bits (register class decided below,
                         * exactly like _Float16). */
                        if (!c->expr.is_float) {
                            int fconv = zc_alloc_temp(c);
                            ir_emit_cvtsi2sd(c, (uint32_t)fconv, (uint32_t)temp);
                            temp = fconv;
                        }
                        int hbits = zc_alloc_temp(c);
                        zc_emit_cvtd2bf(c, (uint32_t)hbits, (uint32_t)temp);
                        temp = hbits;
                        c->expr.is_float = 0;
                        half_bits_ready = true;
                    } else if (param_is_fp && !c->expr.is_float) {
                        int conv_temp = zc_alloc_temp(c);
                        conv_temp = zc_emit_int_to_double_node(c, arena, arg, temp, pt->tag == TYPE_FLOAT);
                        temp = conv_temp;
                        c->expr.is_float = 1;
                    } else if (!param_is_fp && c->expr.is_float &&
                               pt && (pt->tag == TYPE_INT128 || pt->tag == TYPE_UINT128)) {
                        temp = zc_emit_fp_to_i128(c, temp, pt->tag == TYPE_UINT128);
                        c->expr.is_128 = 1;
                    } else if (!param_is_fp && c->expr.is_float) {
                        if (pt && pt->tag == TYPE_BOOL) temp = lower_bool_from_double(c, temp);
                        else {
                            int conv_temp = zc_emit_fp_to_int(c, temp, pt->size, zero_cc_type_is_unsigned(pt));
                            zero_cc_emit_int_extend(c, conv_temp, pt);
                            temp = conv_temp;
                        }
                        c->expr.is_float = 0;
                    } else if (!param_is_fp && !c->expr.is_float) {
                        zero_cc_emit_int_extend(c, temp, pt);
                    }
                    arg_is_wide_fp = arg_is_wide_fp_local;
                }
                if (arg_is_f128 && !arg_is_dec128) {
                    /* Convert the lowered argument to an address-form
                     * quad object (a no-op when it already is one);
                     * marshalling below spills its two halves into
                     * consecutive FP slots. */
                    TypeInfo *qati = arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
                    temp = zc_f128_convert_temp(c, temp, qati);
                }
                if (arg_dec_width) {
                    /* Convert the lowered argument to the parameter's
                     * decimal width (a no-op when it already is);
                     * marshalling below treats the _Decimal64 form like
                     * any FP argument (raw bits via fstore). */
                    TypeInfo *dati = arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
                    temp = zc_dec_from_value(c, temp, dati, arg_dec_width);
                }
                if (!arg_is_long_double && (!c->opts.ext80_long_double || !formal) && c->tgt.isa == ISA_X86_64 && !callee_is_ms_abi) { /* 524: LD detect any callee */
                    TypeInfo *lati = arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL;
                    if (lati && lati->is_long_double && lati->kind == TYPE_KIND_DOUBLE) arg_is_long_double = true;
                }
                param_idx++;
                if (callee_is_ms_abi) {
                    if (lower_call_arg_ms_abi(c, arena, arg, param_idx <= eff_param_count && eff_params ? &eff_params[param_idx - 1] : NULL, abi_float_arg, arg_is_f32_va, arg_node, &fp_arg_idx, fp_spill_offsets, fp_spill_stack_pos, &int_arg_idx, int_spill_offsets, int_spill_stack_pos, is_callee_variadic, &ms_slot, named_params, param_idx, &stack_arg_count, temp)) {
                        arg = arg_node ? arg_node->next : AST_NULL;
                        continue;
                    }
                }
                if (a32_group_mode && param_idx <= eff_param_count) {
                    if (zc_a32_group_call_arg(c, arena, arg, &eff_params[param_idx - 1], temp, &a32_fp_used,
                            &stack_arg_count, &fp_stream, &int_arg_idx, int_spill_offsets, int_spill_stack_pos,
                            &fp_arg_idx, fp_spill_offsets, fp_spill_stack_pos, &gp_stream)) {
                        arg = arg_node ? arg_node->next : AST_NULL;
                        continue;
                    }
                }
                /* C99 complex argument: two FP slots (real, imag) or GPR(s);
                 * the argument lowered to the object ADDRESS; spill halves. */
                {
                    bool arg_is_var_arg = is_callee_variadic && (param_idx > named_params);
                    const ZeroCCType *a32_named_cx_double = zc_vfp_arg_abi(c) && zc_a32_base_pcs(c, is_callee_variadic) &&
                        !arg_is_var_arg && (!(callee_fn && callee_fn->is_nested) || chain_call) &&
                        zc_a32_base_complex_double(formal) ? formal : NULL;
                    bool cx_x87 = zc_abi_sysv_x87(c, callee_is_ms_abi) && !(callee_fn && callee_fn->is_nested);
                    if (lower_call_arg_complex(c, arg_node, &callee_fn, &fp_arg_idx, fp_regs_avail,
                            fp_spill_offsets, fp_spill_stack_pos, &fp_stream, gp_regs_avail, &gp_stream,
                            &int_arg_idx, int_spill_offsets, int_spill_stack_pos, param_idx, arg_is_var_arg,
                            is_callee_variadic, &stack_arg_count, &temp, cx_x87, a32_named_cx_double)) {
                        arg = arg_node ? arg_node->next : AST_NULL;
                        continue;
                    }
                }
                /* GNU variably-modified struct argument: two consecutive
                 * GPR units - the object address, then the total runtime
                 * size (the callee stores the size in the parameter's VLA
                 * slot for runtime sizeof). Must run before the struct
                 * chunk / hidden-pointer branches, which key off the
                 * STATIC (placeholder) size. */
                {
                    if (lower_call_arg_vla_struct(c, arena, arg, arg_node, gp_regs_avail, &gp_stream, &int_arg_idx, int_spill_offsets, int_spill_stack_pos, &stack_arg_count, temp)) {
                        arg = arg_node ? arg_node->next : AST_NULL;
                        continue;
                    }
                }
                bool is_var_arg = is_callee_variadic && (param_idx > named_params); /* same value lower_call_arg_complex saw */
                {
                    const ZeroCCType *formal_u32 = param_idx >= 1 && param_idx <= eff_param_count
                                                       ? &eff_params[param_idx - 1] : NULL;
                    if (zc_rv64_is_u32(c, formal_u32, arg_node ? ast_node_get_typeinfo(c, arg_node) : NULL)) {
                        int wide = zc_alloc_temp(c); /* temp may be a live variable */
                        ir_emit_mov_reg(c, wide, temp);
                        ir_emit_sext(c, wide, 4);
                        temp = wide;
                    }
                }

                bool a32_named_fp = zc_vfp_arg_abi(c) && zc_a32_base_pcs(c, is_callee_variadic) &&
                    !is_var_arg && (!(callee_fn && callee_fn->is_nested) || chain_call) &&
                    (param_idx <= eff_param_count ? zc_a32_base_fp_scalar(&eff_params[param_idx - 1])
                                                  : !is_callee_variadic && eff_param_count == 0);
                if (c->expr.is_float && a32_named_fp && abi_float_arg) {
                    zc_ilp32_call_spill_float(c, temp, gp_regs_avail, &gp_stream, &stack_arg_count,
                                              &int_arg_idx, int_spill_offsets, int_spill_stack_pos);
                    c->expr.is_float = 0;
                } else if (c->expr.is_float && zc_target_traits(c)->vararg_floats_in_gpr &&
                           (is_var_arg || a32_named_fp) &&
                           !(c->tgt.isa != ISA_X86_64 && c->tgt.isa != ISA_AARCH64 && (arg_is_half_fp || arg_is_bf16_fp))) {
                    /* In RISC-V psABI and ARM AAPCS, variadic FP arguments are passed in integer registers/stack.
                     * (AArch32 and RISC-V _Float16/__bf16 are NOT widened: they take one core word via the half branch below.) */
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    int32_t slot = c->loc.stack_frame;
                    ir_emit_fstore(c, (uint32_t)temp, TEMP_NONE, -slot);
                    c->expr.is_float = 0;

                    if (zc_target_is_32bit(c)) {
                        bool ordinary_fp = formal ? zc_a32_base_fp_scalar(formal) :
                            arg_ti && (arg_ti->kind == TYPE_KIND_FLOAT || arg_ti->kind == TYPE_KIND_DOUBLE) &&
                            !arg_ti->is_long_double && !arg_ti->is_float128 && !arg_ti->is_decimal;
                        const Abi32A32PairRule *rule = c->tgt.isa == ISA_AARCH32 && ordinary_fp &&
                            (!callee_fn || !callee_fn->is_nested || chain_call) ? abi32_a32_base_pair_rule(ABI32_FP64) : NULL;
                        int gp = gp_stream, stack = stack_arg_count;
                        int core_pad = 0;
                        ZcScalarPair pair;
                        if (rule) {
                            Abi32A32Pair p = abi32_a32_take_base_pair(rule, &gp, &stack, &core_pad);
                            pair = (ZcScalarPair){p.gpr, p.gpr >= 0 ? rule->words : 0, p.stack};
                        } else if (c->tgt.isa == ISA_RISCV32 && ordinary_fp &&
                                   gp_regs_avail == ABI32_RV32_CORE_REGS) {
                            Abi32Rv32Pair p = abi32_rv32_take_unnamed_pair(&gp, &stack, &core_pad);
                            pair = (ZcScalarPair){p.gpr, p.gpr_words, p.stack};
                        } else {
                            core_pad = gp < gp_regs_avail ? gp & 1 : 0;
                            gp += core_pad;
                            pair = zc_scalar_arg32_pair(c, false, gp_regs_avail, &gp, &stack);
                        }
                        for (int pad = 0; pad < core_pad; ++pad) {
                            int dummy = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, dummy, 0);
                            int_spill_stack_pos[int_arg_idx] = 255;
                            gp_stream++;
                            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                            c->loc.stack_frame += 8;
                            int_spill_offsets[int_arg_idx] = c->loc.stack_frame;
                            ir_emit_store(c, dummy, BE(c)->fp_reg, -int_spill_offsets[int_arg_idx]);
                            int_arg_idx++;
                        }
                        if (pair.gpr_words) {
                            int_spill_stack_pos[int_arg_idx] = 255;
                            int_spill_offsets[int_arg_idx] = slot;
                            gp_stream++;
                            int_arg_idx++;

                            int_spill_stack_pos[int_arg_idx] = 255;
                            int_spill_offsets[int_arg_idx] = slot - 4;
                            gp_stream++;
                            int_arg_idx++;
                        } else {
                            gp_stream = gp;
                            stack_arg_count = pair.stack;
                            int_spill_stack_pos[int_arg_idx] = (uint8_t)(stack_arg_count++);
                            int_spill_offsets[int_arg_idx] = slot;
                            int_arg_idx++;

                            int_spill_stack_pos[int_arg_idx] = (uint8_t)(stack_arg_count++);
                            int_spill_offsets[int_arg_idx] = slot - 4;
                            int_arg_idx++;
                        }
                    } else {
                        int_spill_stack_pos[int_arg_idx] = (gp_stream < gp_regs_avail) ? 255 : (uint8_t)(stack_arg_count++);
                        gp_stream++;
                        int_spill_offsets[int_arg_idx] = slot;
                        int_arg_idx++;
                    }
                } else if (arg_is_long_double && zc_abi_sysv_x87(c, callee_is_ms_abi) &&
                           !(callee_fn && callee_fn->is_nested) &&
                           (eff_param_count == 0 || param_idx > eff_param_count ||
                            eff_params[param_idx - 1].is_long_double)) {
                    /* SysV long double uses a 16-byte x87 stack slot.
                     * A declared double parameter still rides the FP stream. */
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    int32_t double_slot = c->loc.stack_frame;
                    ir_emit_fstore(c, (uint32_t)temp, TEMP_NONE, -double_slot);

                    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                    c->loc.stack_frame += 16;
                    int32_t arg_slot = c->loc.stack_frame;
                    /* Zero the full 16-byte slot first so the 6 padding
                     * bytes after the 10-byte 80-bit value are clean. */
                    int z8 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, z8, 0);
                    ir_emit_store(c, z8, BE(c)->fp_reg, -arg_slot);
                    ir_emit_store(c, z8, BE(c)->fp_reg, -(arg_slot - 8));
                    zc_x87_ld_out(c, -double_slot, -arg_slot);

                    if (stack_arg_count & 1) stack_arg_count++; /* 16B slot alignment */
                    for (int ch = 0; ch < 2 && int_arg_idx < IR_CALL_MAX_ARGS; ch++) {
                        int_spill_stack_pos[int_arg_idx] = (uint8_t)(stack_arg_count++);
                        /* Frame offsets are negative from the frame base:
                         * larger positive slot indices map to lower
                         * addresses, so the high 8-byte chunk is arg_slot-8. */
                        int_spill_offsets[int_arg_idx] = arg_slot - ch * 8;
                        int_arg_idx++;
                    }
                    c->expr.is_float = 0;
                } else if (arg_is_dec32_fp) {
                    /* _Decimal32 argument (gcc FP-register ABI): the
                     * BID pattern rides the FP stream in the low 32
                     * bits of the XMM register. The bits temp is an
                     * integer temp (already converted above); spill it
                     * into an FP spill slot exactly like a _Float16
                     * argument - recording it in the FP stream also
                     * makes it count toward %al on variadic calls. */
                    fp_spill_stack_pos[fp_arg_idx] = (fp_stream < fp_regs_avail) ? 255 : (uint8_t)(stack_arg_count++);
                    fp_stream++;
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    fp_spill_offsets[fp_arg_idx] = c->loc.stack_frame;
                    ir_emit_store(c, (uint32_t)temp, BE(c)->fp_reg, -fp_spill_offsets[fp_arg_idx]);
                    fp_arg_idx++;
                } else if (arg_is_half_fp || arg_is_bf16_fp) {
                    /* _Float16 argument (gcc FP-register ABI; this is
                     * the x86-64 xmm instance): spill the
                     * binary16 bits into an FP spill slot - the call
                     * preamble loads the slot's low bits into the next
                     * XMM register (or pushes the slot as a stack arg
                     * past XMM7), and recording the arg in the FP stream
                     * makes it count toward %al on variadic calls. The
                     * bits temp is a clean zero-extended u16 (cvtd2h
                     * materializes it via movd), so an 8-byte slot store
                     * leaves the register's upper bits zero. */
                    if (!half_bits_ready) {
                        if (!c->expr.is_float) {
                            int fconv = zc_alloc_temp(c);
                            ir_emit_cvtsi2sd(c, (uint32_t)fconv, (uint32_t)temp);
                            temp = fconv;
                        }
                        int hbits = zc_alloc_temp(c);
                        if (arg_is_bf16_fp) zc_emit_cvtd2bf(c, (uint32_t)hbits, (uint32_t)temp);
                        else zc_emit_cvtd2h(c, (uint32_t)hbits, (uint32_t)temp);
                        temp = hbits;
                        c->expr.is_float = 0;
                    }
                    if (zc_half_in_core_words(c, zc_a32_base_pcs(c, is_callee_variadic || abi_sig_variadic), is_var_arg, fp_stream >= fp_regs_avail)) {
                        /* AAPCS base PCS: in a variadic call every
                         * argument, _Float16/__bf16 included, travels in
                         * the core register/stack word stream - the VFP
                         * (S-lane) variant applies to fixed prototypes
                         * only. The bits temp is a clean zero-extended
                         * u16, so one 4-byte word carries the argument,
                         * exactly like an int. */
                        int_spill_stack_pos[int_arg_idx] = (gp_stream < gp_regs_avail) ? 255 : (uint8_t)(stack_arg_count++);
                        gp_stream++;
                        c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                        c->loc.stack_frame += 8;
                        int_spill_offsets[int_arg_idx] = c->loc.stack_frame;
                        ir_emit_store(c, temp, BE(c)->fp_reg, -int_spill_offsets[int_arg_idx]);
                        int_arg_idx++;
                    } else {
                        fp_spill_stack_pos[fp_arg_idx] = (fp_stream < fp_regs_avail) ? 255 : (uint8_t)(stack_arg_count++);
                        fp_stream++;
                        c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                        c->loc.stack_frame += 8;
                        zc_rv_box_half(c, temp);
                        ir_emit_store(c, temp, BE(c)->fp_reg, -c->loc.stack_frame);
                        fp_spill_offsets[fp_arg_idx] = c->loc.stack_frame | zc_half_slot_kind(c);
                        fp_arg_idx++;
                    }
                } else if (arg_is_f128 && zc_rv32_scalar_quad(c)) {
                    temp = zc_emit_f128_copy(c, temp);
                    int_spill_stack_pos[int_arg_idx] = gp_stream < gp_regs_avail ? 255 : (uint8_t)stack_arg_count++;
                    gp_stream++;
                    c->loc.stack_frame = ((c->loc.stack_frame + 3) & ~3) + 4;
                    int_spill_offsets[int_arg_idx++] = c->loc.stack_frame;
                    ir_emit_store(c, temp, BE(c)->fp_reg, -c->loc.stack_frame);
                } else if (arg_is_f128 && zc_rv64_scalar_quad(c)) {
                    zc_rv64_spill_quad_arg(c, temp, is_var_arg, gp_regs_avail, &gp_stream,
                                          &stack_arg_count, &int_arg_idx, int_spill_offsets, int_spill_stack_pos);
                } else if (a64_short_vec || arg_is_f128 || arg_is_dec128) {
                    zc_call_spill_a64_short_or_quad(c, temp, a64_short_vec, &fp_arg_idx, &fp_stream, fp_regs_avail,
                                         &stack_arg_count, fp_spill_offsets, fp_spill_stack_pos);
                } else if (c->expr.is_float && c->tgt.isa == ISA_RISCV64 &&
                           !is_var_arg && fp_stream >= fp_regs_avail &&
                           !(callee_fn && callee_fn->is_nested) &&
                           (param_idx <= eff_param_count ? zc_rv64_named_fp(&eff_params[param_idx - 1])
                            : eff_param_count == 0 && !arg_is_long_double && !arg_is_wide_fp && !arg_is_f32_va) &&
                           int_arg_idx + fp_arg_idx < IR_CALL_MAX_ARGS) {
                    zc_rv64_call_spill_fp(c, temp, abi_float_arg, gp_regs_avail, &gp_stream,
                                         &stack_arg_count, &int_arg_idx, int_spill_offsets, int_spill_stack_pos);
                    fp_stream++;
                } else if (c->expr.is_float) {
                    /* Sprint 585 plain-sequence placement (see the
                     * a32_fp_plain prescan): register arguments keep
                     * their tagged FP spill slot for the emitters'
                     * abi32_assign load; stack arguments ride the int
                     * word stream (float one slot, double an aligned
                     * pair), which the callee mirrors. */
                    bool a32_plain_arg = a32_fp_plain && !is_var_arg &&
                        !arg_is_long_double && !arg_is_wide_fp && !arg_is_f32_va &&
                        param_idx >= 1 && param_idx <= eff_param_count &&
                        (eff_params[param_idx - 1].tag == TYPE_FLOAT ||
                         eff_params[param_idx - 1].tag == TYPE_DOUBLE) &&
                        int_arg_idx + fp_arg_idx <= IR_CALL_MAX_ARGS - 2;
                    if (a32_plain_arg && fp_arg_idx != a32_fp_table_expect)
                        a32_plain_arg = false;  /* another FP entry intervened */
                    if (a32_plain_arg) {
                        unsigned lanes = zc_scalar_layout(c, abi_float_arg ? 4 : 8, true).words;
                        int lane = abi32_a32_take_vfp(&a32_fp_used, lanes, lanes);
                        if (lane < 0) {
                            if (abi_float_arg)
                                zc_ilp32_call_spill_float(c, temp, 0, &gp_stream, &stack_arg_count,
                                                          &int_arg_idx, int_spill_offsets,
                                                          int_spill_stack_pos);
                            else
                                zc_ilp32_call_spill_double(c, temp, gp_regs_avail, &gp_stream,
                                                           &stack_arg_count, &int_arg_idx,
                                                           int_spill_offsets, int_spill_stack_pos, NULL);
                            fp_stream++;
                        } else {
                            zc_call_spill_fp(c, temp, abi_float_arg, false, &fp_arg_idx,
                                             &fp_stream, 16, &stack_arg_count,
                                             fp_spill_offsets, fp_spill_stack_pos);
                            a32_fp_table_expect = fp_arg_idx;
                        }
                    }
                    if (!a32_plain_arg) {
                    /* AArch32's eight double arguments fill all 16 s lanes.
                     * Leave other VFP window shapes on their existing path. */
                    bool a32_double_window = zc_vfp_arg_abi(c) && fp_arg_idx == 8;
                    if (a32_double_window) {
                        for (int f = 0; f < 8; f++)
                            if ((fp_spill_offsets[f] >> 24) != ZC_FPSLOT_F64) a32_double_window = false;
                    }
                    if (c->tgt.isa == ISA_RISCV32 && fp_stream >= fp_regs_avail &&
                        (!(callee_fn && callee_fn->is_nested) || chain_call || rv32_fixed_nested) &&
                        abi_float_arg && !is_var_arg &&
                        int_arg_idx + fp_arg_idx <= IR_CALL_MAX_ARGS - 2) {
                        /* Named float past the fa window: ilp32d passes its raw
                         * word in the next free a-register, then the stack
                         * (Sprint 584; was wrongly stack-only, so a mixed
                         * caller read garbage for the 9th+ float argument). */
                        zc_ilp32_call_spill_float(c, temp, gp_regs_avail, &gp_stream, &stack_arg_count,
                                                  &int_arg_idx, int_spill_offsets, int_spill_stack_pos);
                        fp_stream++;
                    } else if ((a32_double_window || c->tgt.isa == ISA_RISCV32) && fp_stream >= fp_regs_avail &&
                        (!(callee_fn && callee_fn->is_nested) || chain_call || rv32_fixed_nested) &&
                        !abi_float_arg && !arg_is_f32_va && !arg_is_long_double && !arg_is_wide_fp &&
                        int_arg_idx + fp_arg_idx <= IR_CALL_MAX_ARGS - 2) {
                        zc_ilp32_call_spill_double(c, temp, gp_regs_avail, &gp_stream, &stack_arg_count,
                            &int_arg_idx, int_spill_offsets, int_spill_stack_pos, is_var_arg ? NULL : formal);
                        fp_stream++;
                    } else if (arg_is_wide_fp) {
                        /* __float128 / _Float128 / _Float64x: 16 bytes =
                         * 2 SSE eightbytes (xmmN:xmmN+1), matching gcc's
                         * System V ABI. ZeroCC's value model holds the
                         * double value in the low 8 bytes; the high 8 bytes
                         * are zero. */
                        /* Sprint 744: claim four S lanes in group mode. */
                        int a32_wide_lane = a32_group_mode ? abi32_a32_take_vfp(&a32_fp_used, 4, 2) : -2;
                        if (a32_wide_lane == -1) {
                            zc_a32_group_call_f128_stack(c, temp, &stack_arg_count, &int_arg_idx, int_spill_offsets, int_spill_stack_pos);
                            fp_stream += 2;
                        } else for (int chunk = 0; chunk < 2; chunk++) {
                            fp_spill_stack_pos[fp_arg_idx] = (a32_wide_lane >= 0 || (a32_wide_lane == -2 && fp_stream < fp_regs_avail)) ? 255 : (uint8_t)(stack_arg_count++);
                            fp_stream++;
                            c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                            c->loc.stack_frame += 8;
                            fp_spill_offsets[fp_arg_idx] = c->loc.stack_frame;
                            if (a32_wide_lane >= 0) fp_spill_offsets[fp_arg_idx] |= (ABI32_A32_FPSLOT_D0 + a32_wide_lane / 2 + chunk) << 24;
                            if (chunk == 0) {
                                ir_emit_fstore(c, (uint32_t)temp, TEMP_NONE,
                                               -(fp_spill_offsets[fp_arg_idx] & ZC_FPSLOT_OFF_MASK));
                            } else {
                                /* High 8 bytes = zero. */
                                int zero = zc_alloc_temp(c);
                                ir_emit_mov_imm(c, zero, 0);
                                ir_emit_store(c, (uint32_t)zero, BE(c)->fp_reg,
                                               -(fp_spill_offsets[fp_arg_idx] & ZC_FPSLOT_OFF_MASK));
                            }
                            fp_arg_idx++;
                        }
                    } else {
                        zc_call_spill_fp(c, temp, (abi_float_arg && !is_var_arg) || arg_is_f32_va,
                                          is_var_arg, &fp_arg_idx, &fp_stream, fp_regs_avail,
                                          &stack_arg_count, fp_spill_offsets, fp_spill_stack_pos);
                    }
                    }
                } else {
                    lower_call_arg_by_value(c, arena, arg, arg_node, callee_fn, callee_is_ms_abi, eff_param_count, eff_params, &fp_arg_idx, fp_regs_avail, fp_spill_offsets, fp_spill_stack_pos, &fp_stream, gp_regs_avail, &gp_stream, &int_arg_idx, int_spill_offsets, int_spill_stack_pos, is_callee_variadic, &mem_arg_range_count, &mem_arg_range_off, &mem_arg_range_pending, &mem_arg_range_pos, named_params, param_idx, &stack_arg_count, &temp);
                }
                arg_node = zero_cc_ast_get(arena, arg);
                arg = arg_node ? arg_node->next : AST_NULL;
            }

            /* Reload arguments from stack slots immediately before call */
            int int_reload_idx = 0;
            int fp_reload_idx = 0;

            /* callee_uses_sret was computed before the arg loop (it also
             * sets the initial gp_stream for the sret slot). */
            int sret_buf_temp = 0;
            int32_t buf_stack_off = 0;

            /* >16 byte struct return requires caller to allocate buffer:
             * - System V AMD64 (x86-64) & RISC-V LP64D: pass address as first integer argument (RDI / a0, is_fp = 0)
             * - AArch64 AAPCS64: pass address in x8 (Indirect Result Location Register, is_fp = 3), user args start at x0 */
            if (callee_uses_sret) {
                c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                int32_t sret_alloc_sz = (int32_t)(8 * zc_group_layout(call_ret_type.size, 8, 8).units);
                c->loc.stack_frame += sret_alloc_sz;
                buf_stack_off = c->loc.stack_frame;

                sret_buf_temp = zc_alloc_temp(c);
                ir_emit_lea(c, sret_buf_temp, BE(c)->fp_reg, -buf_stack_off);

                if (all_arg_count < IR_CALL_MAX_ARGS) {
                    all_arg_temps[all_arg_count] = sret_buf_temp;
                    all_arg_is_fp[all_arg_count] = group_result.reserved_gp ? 0 : 3;
                    all_arg_count++;
                }
            }

            /* Then reload user integer arguments */
            uint8_t all_arg_stack_pos[IR_CALL_MAX_ARGS];

            /* Variadic calls use a private static chain; the legacy ABI
             * passes captures as leading arguments. */
            int chain = TEMP_NONE;
            if (chain_call) {
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += (int32_t)(32 * callee_fn->nested_captured_count);
                int32_t chain_off = c->loc.stack_frame;
                chain = zc_alloc_temp(c);
                ir_emit_lea(c, chain, BE(c)->fp_reg, -chain_off);
                for (size_t ci = 0; ci < callee_fn->nested_captured_count; ci++) {
                    ZeroCCSym *sym = zero_cc_find_local(c, callee_fn->param_names[ci]);
                    if (!sym) sym = &callee_fn->enclosing_local_snapshot[ci];
                    int ptr = zc_sym_addr(c, sym, 0);
                    ir_emit_store(c, ptr, BE(c)->fp_reg, -chain_off + (int32_t)(32 * ci));
                }
            } else if (!is_indirect_call && callee_fn && callee_fn->is_nested &&
                callee_fn->nested_captured_count > 0 &&
                callee_fn->enclosing_local_snapshot) {
                int cap_gp = (int)group_result.reserved_gp, cap_stk = 0;
                for (size_t ci = 0; ci < callee_fn->nested_captured_count &&
                     all_arg_count < IR_CALL_MAX_ARGS; ci++) {
                    /* Prefer the LIVE enclosing local (it carries
                     * is_capture_mirror, set when the enclosing function
                     * is compiled - after this nested function was
                     * registered, so the registration-time snapshot copy
                     * never has the flag; a stale flag would make a
                     * multi-level call pass &slot instead of the pointer
                     * value - c-torture execute/20061220-1).
                     * Fallback to the snapshot if the lookup fails. */
                    ZeroCCSym *cap_sym = zero_cc_find_local(c,
                                                            callee_fn->enclosing_local_snapshot[ci].name);
                    if (!cap_sym)
                        cap_sym = &callee_fn->enclosing_local_snapshot[ci];
                    bool byref = (callee_fn->nested_capture_byref &&
                                  callee_fn->nested_capture_byref[ci]);
                    int val_temp;
                    if (byref) {
                        /* zc_sym_addr returns, for an is_capture_mirror
                         * symbol (multi-level nesting), the POINTER
                         * VALUE - the enclosing storage address - and
                         * for a plain local the address of its storage.
                         * That is exactly what the nested function's
                         * pointer-routed body expects either way. */
                        val_temp = zc_sym_addr(c, cap_sym, 0);
                    } else {
                        /* Load the current value of the captured variable
                         * from the enclosing function's frame. */
                        val_temp = zc_alloc_temp(c);
                        if (cap_sym->type.tag == TYPE_FLOAT) {
                            int a = zc_sym_addr(c, cap_sym, 0);
                            ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)a);
                        } else if (cap_sym->type.tag == TYPE_DOUBLE) {
                            int a = zc_sym_addr(c, cap_sym, 0);
                            ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)a);
                        } else {
                            zc_sym_load(c, cap_sym, 0, val_temp);
                        }
                    }
                    all_arg_temps[all_arg_count] = val_temp;
                    all_arg_is_fp[all_arg_count] = byref ? 0 :
                        ((cap_sym->type.tag == TYPE_FLOAT ||
                          cap_sym->type.tag == TYPE_DOUBLE) ? 1 : 0);
                    all_arg_stack_pos[all_arg_count] = ((byref || cap_sym->type.tag != TYPE_FLOAT) && cap_gp++ >= gp_regs_avail) ? (uint8_t)cap_stk++ : 255;
                    all_arg_count++;
                }
            }

            /* Sprint 99: nonlocal goto pairs, after the captures and
             * before the user args (the callee's hidden (rbp, rsp) params
             * per ancestor scope, outermost first). For pair i: if i is
             * below this function's own depth, forward this function's
             * own pair slot i; the last pair (i == this depth) is THIS
             * function's frame: (LEA 0, SP snapshot slot). */
            if (!is_indirect_call && callee_fn && callee_fn->is_nested &&
                callee_fn->goto_pair_count > 0) {
                ZeroCCFunction *cur_fn2 = &c->syms.functions[c->lowering.current_func_idx];
                int my_depth = 0;
                for (size_t ai = cur_fn2->nested_enclosing_fn_idx;
                     ai != (size_t)-1; ) {
                    my_depth++;
                    if (!c->syms.functions[ai].is_nested) break;
                    ai = c->syms.functions[ai].nested_enclosing_fn_idx;
                }
                for (int pi = 0; pi < callee_fn->goto_pair_count &&
                                 all_arg_count < IR_CALL_MAX_ARGS; pi++) {
                    int rbp_t = zc_alloc_temp(c);
                    int rsp_t = zc_alloc_temp(c);
                    if (pi < my_depth) {
                        char nm[48];
                        snprintf(nm, sizeof(nm), "__nlgbp_%d", pi);
                        ZeroCCSym *s1 = zero_cc_find_local(c, nm);
                        snprintf(nm, sizeof(nm), "__nlbsp_%d", pi);
                        ZeroCCSym *s2 = zero_cc_find_local(c, nm);
                        if (!s1 || !s2) break;
                        zc_sym_load(c, s1, 0, rbp_t);
                        zc_sym_load(c, s2, 0, rsp_t);
                    } else {
                        ir_emit_lea(c, rbp_t, BE(c)->fp_reg, 0);
                        if (c->lowering.sp_snap_off > 0) {
                            /* ir_emit_load takes an ADDITIVE displacement; the
                             * slot sits at frame offset -sp_snap_off. */
                            ir_emit_load(c, rsp_t, BE(c)->fp_reg,
                                         -(int)c->lowering.sp_snap_off);
                        } else {
                            /* no snapshot reserved (shouldn't happen): the
                             * prologue sub amount is 16-rounded frame +
                             * the ISA push distance - approximate with
                             * LEA -frame (wrong under OFP, but this path
                             * is unreachable when the reservation ran). */
                            ir_emit_lea(c, rsp_t, BE(c)->fp_reg,
                                        -(int)c->loc.stack_frame);
                        }
                    }
                    all_arg_temps[all_arg_count] = rbp_t;
                    all_arg_is_fp[all_arg_count] = 0;
                    all_arg_stack_pos[all_arg_count] = 255;
                    all_arg_count++;
                    all_arg_temps[all_arg_count] = rsp_t;
                    all_arg_is_fp[all_arg_count] = 0;
                    all_arg_stack_pos[all_arg_count] = 255;
                    all_arg_count++;
                }
            }

            for (int a = 0; a < int_arg_idx && all_arg_count < IR_CALL_MAX_ARGS; a++) {
                int reload_temp = zc_alloc_temp(c);
                ir_emit_load(c, reload_temp, BE(c)->fp_reg, -int_spill_offsets[a]);
                all_arg_temps[all_arg_count] = reload_temp;
                all_arg_is_fp[all_arg_count] = 0;
                all_arg_stack_pos[all_arg_count] = int_spill_stack_pos[a];
                all_arg_count++;
                int_reload_idx++;
            }

            /* Then reload FP arguments (f >= fp_regs_avail are stack args;
             * the FLOAD reload is unused for those - the call site pushes
             * them from the same spill slot via a GPR). */
            for (int f = 0; f < fp_arg_idx && all_arg_count < IR_CALL_MAX_ARGS; f++) {
                int reload_temp = zc_alloc_temp(c);
                ir_emit_fload(c, reload_temp, TEMP_NONE, -(fp_spill_offsets[f] & ZC_FPSLOT_OFF_MASK));
                all_arg_temps[all_arg_count] = reload_temp;
                all_arg_is_fp[all_arg_count] = 1;
                all_arg_stack_pos[all_arg_count] = fp_spill_stack_pos[f];
                all_arg_count++;
                fp_reload_idx++;
            }

            /* Sprint 158 x86-64: the range memory-arg (a >32-chunk >16B
             * struct arg) is recorded in the lowering ir_ctx (pos/count/
             * source frame offset) and emitted by the call emitters from
             * there - it takes NO all_arg stream entry (the 16K+ chunk
             * span must not blow the OP_CALL_ARG stream either). */

            /* Reload indirect callee pointer if needed */
            if (is_indirect_call && all_arg_count < IR_CALL_MAX_ARGS) {
                int callee_reload_temp = zc_alloc_temp(c);
                ir_emit_load(c, callee_reload_temp, BE(c)->fp_reg, -indirect_callee_spill_off);
                all_arg_temps[all_arg_count] = callee_reload_temp;
                all_arg_is_fp[all_arg_count] = 2; /* 2 marks indirect callee register */
                all_arg_stack_pos[all_arg_count] = 255;
                all_arg_count++;
            }
            if (callee_uses_sret) all_arg_stack_pos[0] = callee_is_ms_abi ? 240 : 255;  /* sret entry is always a register arg */

            if (chain_call) {
                if (all_arg_count == IR_CALL_MAX_ARGS) {
                    diag_report_error_at_token(c, "too many arguments for variadic capturing call");
                    { int _zc_ret = (VREG_0); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
                }
                all_arg_temps[all_arg_count] = chain;
                all_arg_is_fp[all_arg_count] = ZC_CALL_ARG_CHAIN;
                all_arg_stack_pos[all_arg_count++] = 255;
            }

            /* Emit IR call (NULL name for indirect calls) */
            /* The emitted symbol is the function's actual emission name:
             * nested callees are mangled (zero_cc_resolve_callee resolved
             * them), and `__asm`-labeled callees are renamed (c-torture
             * execute/builtins/{strstr,memops}-asm.c). Unknown callees
             * (function pointers by other names) keep the raw name. */
            const char *emit_name = callee_fn ? zero_cc_fn_emit_symbol(callee_fn) : name;
            zc_a32_softfp_check_call(c, arena, node, &call_ret_type, callee_fn);
            ir_emit_call(c, is_indirect_call ? NULL : emit_name);
            size_t call_ir_idx = ir_get_count(c) > 0 ? ir_get_count(c) - 1 : 0;

            /* Pack argument info into the instruction.
             * Sprint 151c: args 0/1 go in temp_src1/temp_src2; args 2+ are
             * emitted as OP_CALL_ARG pseudo-instructions that follow in the
             * stream (no instr_index-keyed side table). temp_dest = total
             * argument count so consumers know how many OP_CALL_ARG entries
             * to read. */
            if (ir_get_count(c) > 0) {
                Instr *last_instr = (Instr*)&ir_get_buffer(c)[call_ir_idx];
                if (callee_is_ms_abi) {
                    last_instr->alias_group |= ZC_CALL_FLAG_MS_ABI;
                }
                last_instr->temp_dest = (uint32_t)all_arg_count;
                if (all_arg_count > 0) last_instr->temp_src1 = (uint32_t)all_arg_temps[0];
                if (all_arg_count > 1) last_instr->temp_src2 = (uint32_t)all_arg_temps[1];
                last_instr->imm = 0;  /* unused for OP_CALL since C2b */
                /* Sprint 151c: is_fp class of args 0/1 carried in cond/width
                 * (OP_CALL's cond/width are otherwise unused). */
                last_instr->cond = (uint8_t)(all_arg_count > 0 ? all_arg_is_fp[0] : 0);
                last_instr->width = (uint8_t)(all_arg_count > 1 ? all_arg_is_fp[1] : 0);
                /* Sprint 158: stack positions of args 0/1 (255 = register).
                 * The emitters used to hardcode 255 for the first two args -
                 * valid pre-158 (with the hidden-pointer convention the only
                 * possible stack arg at index 0/1 was none), but a System V
                 * MEMORY-arg >16B struct can be the first user argument
                 * (e.g. sret + 24B struct: all_arg[1] rides the caller
                 * stack). imm is unused on OP_CALL (name in imm64). */
                last_instr->imm = (int32_t)(all_arg_count > 0 ? all_arg_stack_pos[0] : 0)
                                 | (int32_t)(all_arg_count > 1 ? all_arg_stack_pos[1] << 8 : 0);
                /* Store the number of FP REGISTER args (clamped: %al / the
                 * callee spill only covers the register slots) in label_idx
                 * before emitting OP_CALL_ARG (which may reallocate the arena
                 * and shift ir_get_count(c) - 1). */
                last_instr->call_fp_regs = (uint8_t)(fp_arg_idx < fp_regs_avail ? fp_arg_idx : fp_regs_avail);
                /* Emit OP_CALL_ARG for each argument beyond the first two. */
                for (int a = 2; a < all_arg_count; a++) {
                    ir_emit_call_arg(c, (uint32_t)all_arg_temps[a], all_arg_is_fp[a], all_arg_stack_pos[a]);
                }
            }

            /* Record float spill offsets and range memory-arg metadata in-stream
             * via OP_CALL_FPSLOT / OP_CALL_RANGE after OP_CALL + OP_CALL_ARG. */
            if (zc_vfp_arg_abi(c) && !a32_group_mode) {
                /* Use scalar VFP placement only for plain float/double.
                 * Unsupported shapes still use their previous whole-call path,
                 * as the callee decides the same way (lowering/core.c). */
                bool all_scalar = fp_arg_idx > 0;
                for (int f = 0; f < fp_arg_idx; f++) {
                    int k = (fp_spill_offsets[f] >> 24) & 0xFF;
                    if (k != ZC_FPSLOT_F32 && k != ZC_FPSLOT_F64) all_scalar = false;
                }
                if (!all_scalar) {
                    for (int f = 0; f < fp_arg_idx; f++)
                        fp_spill_offsets[f] &= ZC_FPSLOT_OFF_MASK;
                }
            }
            for (int f = 0; f < fp_arg_idx; f++) {
                ir_emit_call_fpslot(c, (uint8_t)((fp_spill_offsets[f] >> 24) & 0xFF),
                                    fp_spill_offsets[f] & ZC_FPSLOT_OFF_MASK);
            }
            if (mem_arg_range_pending && mem_arg_range_count > 0) {
                ir_emit_call_range(c, (uint8_t)mem_arg_range_pos,
                                   (int16_t)mem_arg_range_count, mem_arg_range_off);
            }
            zc_record_ret_after_call(c, &call_ret_type, ast_node_get_typeinfo(c, node), callee_uses_sret ? buf_stack_off : 0, callee_is_ms_abi);
            if (callee_is_ms_abi && callee_uses_sret &&
                (zc_zt_is_ext80(c, &call_ret_type) || zc_zt_is_ext80_complex(c, &call_ret_type))) {
                int addr = zc_alloc_temp(c);
                ir_emit_lea(c, addr, BE(c)->fp_reg, -buf_stack_off);
                c->expr.is_float = 0;
                { int _zc_ret = (addr); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
            }

            if (callee_uses_sret && call_ret_type.is_complex && call_ret_type.base && /* ilp32: a0 not kept */
                ((zc_rv32_softfp(c) && call_ret_type.base->size == 8) ||
                 (zc_rv_cx_quad_storage(c, call_ret_type.base->size) && zc_zt_is_quad(c, call_ret_type.base)))) {
                int addr = zc_alloc_temp(c);
                ir_emit_lea(c, addr, BE(c)->fp_reg, -buf_stack_off);
                c->expr.is_float = 0;
                { int _zc_ret = (addr); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
            }

            {
                int ret_temp_rt = 0;
                if (lower_call_complex_ret(c, call_ret_type, call_ir_idx, c->tgt.isa == ISA_X86_64 && !callee_is_ms_abi, callee_uses_sret, &ret_temp_rt)) { int _zc_ret = (ret_temp_rt); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; } /* 526: ST0:ST1 any callee */
            }

            if (zc_zt_is_ext80(c, &call_ret_type) && !callee_is_ms_abi)
                { int _zc_ret = (zc_ext80_from_st0(c)); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }

            if ((call_ret_type.is_half || call_ret_type.is_bf16) &&
                call_ret_type.size == 2 && zc_vfp_arg_abi(c) &&
                zc_a32_base_pcs(c, is_callee_variadic || abi_sig_variadic) && !callee_is_ms_abi &&
                !(callee_fn && callee_fn->is_nested)) {
                /* _Float16/__bf16 result of a variadic call (AAPCS base
                 * PCS): the bits arrive in the low 16 bits of r0, not
                 * s0 - the VFP variant applies to fixed prototypes only.
                 * The upper half of r0 is unspecified, so mask it. */
                int hres = zc_alloc_temp(c);
                ir_emit_mov_reg(c, hres, VREG_0);
                int hmask = zc_alloc_temp(c);
                ir_emit_mov_imm(c, hmask, 0xFFFF);
                int hres16 = zc_alloc_temp(c);
                ir_emit_and(c, hres16, hres, hmask);
                c->expr.is_float = 0;
                { int _zc_ret = (hres16); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
            }

            if (call_ret_type.is_half && call_ret_type.size == 2 &&
                zc_isa_has_half_fp_abi(c) && !callee_is_ms_abi) {
                /* _Float16 return (FP-register ABI): the binary16
                 * bits arrive in the low 16 bits of the FP return
                 * register (VREG_F0).
                 * Materialize them into an integer temp - the form the
                 * value model expects - via a memory round-trip (the
                 * same trick as the _Complex float return above). */
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += 8;
                int32_t hres_off = c->loc.stack_frame;
                int haddr = zc_alloc_temp(c);
                ir_emit_lea(c, haddr, BE(c)->fp_reg, -hres_off);
                ir_emit_vstoresd(c, (uint32_t)haddr, (uint32_t)VREG_F0);
                int hres = zc_alloc_temp(c);
                ir_emit_load_16(c, hres, haddr);
                c->expr.is_float = 0;
                { int _zc_ret = (hres); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
            }

            if (call_ret_type.is_bf16 && call_ret_type.size == 2 &&
                zc_isa_has_half_fp_abi(c) && !callee_is_ms_abi) {
                /* __bf16 return (FP-register ABI): the bfloat16 bits
                 * arrive in the low 16 bits of VREG_F0, exactly like
                 * _Float16 above. */
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += 8;
                int32_t hres_off = c->loc.stack_frame;
                int haddr = zc_alloc_temp(c);
                ir_emit_lea(c, haddr, BE(c)->fp_reg, -hres_off);
                ir_emit_vstoresd(c, (uint32_t)haddr, (uint32_t)VREG_F0);
                int hres = zc_alloc_temp(c);
                ir_emit_load_16(c, hres, haddr);
                c->expr.is_float = 0;
                { int _zc_ret = (hres); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
            }

            if ((zc_zt_is_quad(c, &call_ret_type) || builtin_quad_ret) &&
                !callee_is_ms_abi && zc_nested_quad_abi(c, callee_fn)) {
                c->expr.is_float = 0;
                if (zc_rv32_scalar_quad(c) && callee_uses_sret) {
                    int obj = zc_alloc_temp(c);
                    ir_emit_lea(c, obj, BE(c)->fp_reg, -buf_stack_off);
                    { int _zc_ret = (obj); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
                }
                { int _zc_ret = (zc_f128_collect_result(c)); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
            }

            if (call_ret_type.is_decimal && zc_dec_active(c) &&
                !callee_is_ms_abi && !(callee_fn && callee_fn->is_nested)) {
                int rw = zc_dec_width_zt(&call_ret_type);
                if (rw == 128) {
                    /* _Decimal128 return: the whole 16-byte BID pattern
                     * arrives in xmm0 alone (SSE+SSEUP, like
                     * __float128). Materialize it into a stack object
                     * and return its address. */
                    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                    c->loc.stack_frame += 16;
                    int32_t d128_off = c->loc.stack_frame;
                    int d128_addr = zc_alloc_temp(c);
                    ir_emit_lea(c, d128_addr, BE(c)->fp_reg, -d128_off);
                    ir_emit_vstore(c, (uint32_t)d128_addr, (uint32_t)VREG_F0);
                    c->expr.is_float = 0;
                    { int _zc_ret = (d128_addr); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
                }
                if (rw == 32) {
                    /* _Decimal32 return: the BID pattern arrives in the
                     * low 32 bits of xmm0; capture it raw into an
                     * integer temp (the float path below would
                     * reinterpret it as a binary float). */
                    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                    c->loc.stack_frame += 8;
                    int32_t d32_off = c->loc.stack_frame;
                    int d32_addr = zc_alloc_temp(c);
                    ir_emit_lea(c, d32_addr, BE(c)->fp_reg, -d32_off);
                    ir_emit_vstoresd(c, (uint32_t)d32_addr, (uint32_t)VREG_F0);
                    int d32_res = zc_alloc_temp(c);
                    ir_emit_load_32(c, (uint32_t)d32_res, (uint32_t)d32_addr);
                    c->expr.is_float = 0;
                    { int _zc_ret = (d32_res); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
                }
                /* _Decimal64 falls through: the double branch's fmov
                 * preserves the BID bits in the FP temp. */
            }

            if (call_ret_type.tag == TYPE_FLOAT || call_ret_type.tag == TYPE_DOUBLE) {
                c->expr.is_float = 1;
                /* Materialize the FP result into a tracked temp (C8):
                 * returning VREG_F0 directly leaves xmm0 untracked by
                 * the LRA, so the allocator may assign a later temp
                 * (e.g. a float literal loaded for the RHS of the same
                 * expression) to xmm0 and clobber the result before it
                 * is consumed. */
                int fp_res = zc_alloc_temp(c);
                if (zc_vfp_arg_abi(c) && zc_a32_base_pcs(c, is_callee_variadic || abi_sig_variadic) &&
                    !callee_is_ms_abi && (!(callee_fn && callee_fn->is_nested) || chain_call) &&
                    zc_a32_base_fp_scalar(&call_ret_type)) {
                    /* Base PCS returns a float in r0 or a double in r0:r1.
                     * Save both raw words before allocating an address temp. */
                    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
                    int32_t slot = c->loc.stack_frame;
                    ir_emit_store(c, VREG_0, BE(c)->fp_reg, -slot);
                    if (zc_scalar_layout_zt(c, &call_ret_type).words == 1) {
                        int addr = zc_alloc_temp(c);
                        ir_emit_lea(c, addr, BE(c)->fp_reg, -slot);
                        ir_emit_vloadss(c, fp_res, addr);
                    } else {
                        ir_emit_store(c, VREG_2, BE(c)->fp_reg, -slot + 4);
                        ir_emit_fload(c, fp_res, TEMP_NONE, -slot);
                    }
                } else if ((call_ret_type.is_long_double || builtin_x87_ret) && zc_abi_sysv_x87(c, callee_is_ms_abi)) { /* 524: ST0 any callee */
                    /* Scalar long double returns in ST0; capture through
                     * an m80 scratch so signaling NaNs are not quieted. */
                    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 32;
                    int32_t ld_slot = c->loc.stack_frame;
                    zc_x87_ld_from_st0(c, -(ld_slot - 16), -ld_slot);
                    ir_emit_fload(c, (uint32_t)fp_res, TEMP_NONE, -ld_slot);
                } else if (call_ret_type.tag == TYPE_FLOAT) {
                    /* Sprint 115m: a `float` return arrives with the float
                     * pattern in the LOW 32 bits of xmm0 (upper bits
                     * undefined); cvtss2sd reinterprets that low half as a
                     * single and widens it to the model double. A plain
                     * fmov (movsd) would keep the stale upper half. */
                    ir_emit_cvtss2sd(c, (uint32_t)fp_res, (uint32_t)VREG_F0);
                } else {
                    ir_emit_fmov(c, (uint32_t)fp_res, (uint32_t)VREG_F0);
                }
                { int _zc_ret = (fp_res); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
            }

            c->expr.is_float = 0;
            {
                int ret_temp_rt = 0;
                ZcShortVectorLayout vec = zc_short_vector_result(c, &call_ret_type, ret_variadic);
                if (!callee_uses_sret && !is_callee_variadic && vec.lane == ZC_SHORT_VEC_A64_D) { int _zc_ret = (zc_a64_read_vec8(c)); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
                if (lower_call_vector_ret(c, call_ret_type, call_ir_idx, callee_uses_sret,
                                          callee_is_ms_abi, vec, ret_variadic, &ret_temp_rt)) return ret_temp_rt;
            }
            {
                int ret_temp_rt = 0;
                if (!callee_uses_sret) {
                    ZcHfaLayout pair = zc_hfa_fixed_pair_result(c, &call_ret_type, is_callee_variadic,
                                                                callee_fn && callee_fn->is_nested);
                    if (pair.lanes) { int _zc_ret = (zc_read_fp_pair(c, pair)); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
                    if (!ret_variadic && !is_callee_variadic && !(callee_fn && callee_fn->is_nested) &&
                        zc_rv32_f32_record_result(c, &call_ret_type))
                        { int _zc_ret = (zc_rv32_read_f32_record(c)); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
                }
                if (lower_call_small_struct_ret(c, node, call_ret_type, call_ir_idx, callee_uses_sret, is_callee_variadic, &ret_temp_rt)) { int _zc_ret = (ret_temp_rt); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
            }
            if (callee_uses_sret) {
                /* Sprint 527: the sret buffer holds SysV 80-bit LD slots;
                 * convert inbound to the double model before any use. */
                if (!callee_is_ms_abi && zc_type_has_ld_member(&call_ret_type)) {
                    int buf_addr = zc_alloc_temp(c);
                    ir_emit_lea(c, buf_addr, BE(c)->fp_reg, -buf_stack_off);
                    zc_convert_ld_members(c, buf_addr, &call_ret_type, false);
                }
                int call_res_temp = zc_alloc_temp(c);
                if (group_result.caller_buffer_result || zc_a32_base_pcs(c, false)) {
                    /* AAPCS out-of-line result: do not assume the callee echoes the address. */
                    ir_emit_lea(c, call_res_temp, BE(c)->fp_reg, -buf_stack_off);
                } else {
                    ir_emit_mov_reg(c, call_res_temp, VREG_0);
                }
                /* Sprint 765: 32-bit __int128 sret result is the buffer address. */
                if (call_ret_type.tag == TYPE_INT128 || call_ret_type.tag == TYPE_UINT128) c->expr.is_128 = 1;
                c->expr.is_float = 0; /* 834: sret result is an address */
                { int _zc_ret = (call_res_temp); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
            }

            if (call_ret_type.tag == TYPE_INT128 || call_ret_type.tag == TYPE_UINT128)
                { int _zc_ret = (zc_call_i128_result(c, callee_is_ms_abi)); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }

            if (zc_scalar_i64_pair(c, &call_ret_type)) {
                int lo = zc_alloc_temp(c);
                ir_emit_mov_reg(c, lo, zc_scalar_i64_result_reg(0));
                int hi = zc_alloc_temp(c);
                ir_emit_mov_reg(c, hi, zc_scalar_i64_result_reg(1));
                int res = zc_alloc_temp(c);
                ir_emit_mk64(c, res, lo, hi);
                c->expr.is_float = 0;
                c->expr.is_64 = 1;
                { int _zc_ret = (res); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
            }

            int call_res_temp = zc_alloc_temp(c);
            ir_emit_mov_reg(c, call_res_temp, VREG_0);
            zero_cc_emit_int_extend(c, call_res_temp, &call_ret_type);
            { int _zc_ret = (call_res_temp); c->lowering.a32_pcs = saved_a32_pcs; return _zc_ret; }
}
