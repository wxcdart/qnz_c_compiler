/* AST Lowering - expression cases split out of lower_expr_body (Sprint 381) */

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/expr_internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"

int zc_lower_expr_int(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    (void)ref;
    (void)arena;
    (void)node;
        if (node->flags & 8u) {
            /* Imaginary integer literal (e.g. 200i, 2i):
             * Materialize address-form complex object: (0, val). */
            size_t cesz = (node->flags & 4u) ? 8 : ((node->flags & 2u) ? 8 : 4);
            c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
            c->loc.stack_frame = (c->loc.stack_frame + (int32_t)(cesz * 2) + 7) & ~7;
            int32_t coff = c->loc.stack_frame;
            int ca = zc_alloc_temp(c);
            ir_emit_lea(c, ca, BE(c)->fp_reg, -coff);
            int zr = zc_alloc_temp(c);
            ir_emit_mov_imm(c, zr, 0);
            int vi = zc_alloc_temp(c);
            ir_emit_mov_imm(c, vi, node->int_val);
            ir_emit_store(c, zr, BE(c)->fp_reg, -coff);
            ir_emit_store(c, vi, BE(c)->fp_reg, -coff + (int)cesz);
            c->expr.is_float = 0;
            return ca;
        }
        int us = 0;
        int w = zero_cc_expr_int_info(c, arena, ref, &us);
        if (zc_target_is_32bit(c) && w == 8) {
            int temp = zc_alloc_temp(c);
            ir_emit_mov64_imm(c, temp, node->int_val);
            c->expr.is_float = 0;
            c->expr.is_64 = 1;
            return temp;
        }
        int temp = zc_alloc_temp(c);
        ir_emit_mov_imm(c, temp, node->int_val);
        c->expr.is_float = 0;
        return temp;
}

int zc_lower_expr_vla_slot(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    (void)ref;
    if (node->left != AST_NULL) {
        /* `sizeof` of an expression: `a[i]` and `*p` are sized as one element
         * of what they subscript, when that element has a runtime dimension. */
        const ZeroCCASTNode *e = zero_cc_ast_get(arena, node->left);
        int depth = 0;
        ZeroCCSym *row = NULL;
        if (e && e->tag == NODE_INDEX) {
            row = zc_vm_row_sym(c, arena, e->left, &depth);
            if (!row) row = zc_vm_row_sym(c, arena, e->right, &depth);
        } else if (e && e->tag == NODE_UNOP && e->aux.op == TK_STAR) {
            row = zc_vm_row_sym(c, arena, e->left, &depth);
        }
        c->expr.is_float = 0;
        if (row) return zc_emit_vm_row_stride(c, row, depth);
        int fixed = zc_alloc_temp(c);
        ir_emit_mov_imm(c, fixed, (int32_t)node->int_val);
        return fixed;
    }
        /* Runtime VLA object size (C99 6.5.3.4): load the per-
         * declaration frame slot (VLA param: dim value evaluated at
         * entry; VLA local: allocation size written at the
         * declaration). int_val = c->loc.syms index. */
        int li = (int)node->int_val;
        int temp = zc_alloc_temp(c);
        if (li <= -2 && (size_t)((-li - 2) % ZC_VM_SYM_SPAN) < c->loc.count) {
            /* A row of the named VLA object, parameter or row pointer. */
            temp = zc_emit_vm_row_stride(c, &c->loc.syms[(-li - 2) % ZC_VM_SYM_SPAN],
                                         (-li - 2) / ZC_VM_SYM_SPAN + 1);
        } else if (li >= 0 && (size_t)li < c->loc.count && c->loc.syms[li].vla_slot_off > 0) {
            ir_emit_load(c, temp, BE(c)->fp_reg, -c->loc.syms[li].vla_slot_off);
        } else {
            ir_emit_mov_imm(c, temp, 0);  /* defensive: no slot reserved */
        }
        c->expr.is_float = 0;
        return temp;
}

int zc_lower_expr_vla_dim_slot(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    (void)ref;
    (void)arena;
    (void)node;
        /* GNU VLA struct member dimension: load the value captured
         * when the struct definition executed (GCC semantics). */
        int32_t slot = 0;
        for (int ci = 0; ci < c->lowering.vla_struct_capture_count; ci++) {
            const struct ZeroCCVlaStructCapture *cap = &c->lowering.vla_struct_captures[ci];
            if (cap->count > 0 && cap->count <= 8 && node->s.str &&
                node->desig_idx < (uint32_t)cap->count &&
                strcmp(cap->tag, node->s.str) == 0) {
                slot = cap->slots[node->desig_idx];
                break;
            }
        }
        int temp = zc_alloc_temp(c);
        if (slot > 0) {
            ir_emit_load(c, temp, BE(c)->fp_reg, -slot);
        } else if (node->left != AST_NULL) {
            /* No capture in this function (e.g. the struct was
             * defined in an enclosing function and the size is used
             * from a nested one) - evaluate the original dim expr. */
            ASTRef dim = zero_cc_ast_clone((ZeroCCASTArena *)c->tu_ast_arena, node->left, arena);
            if (dim != AST_NULL) return lower_expr(c, arena, dim);
            ir_emit_mov_imm(c, temp, 0);
        } else {
            ir_emit_mov_imm(c, temp, 0);
        }
        c->expr.is_float = 0;
        return temp;
}

int zc_lower_expr_bool(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    (void)ref;
    (void)arena;
    (void)node;
        int temp = zc_alloc_temp(c);
        ir_emit_mov_imm(c, temp, node->int_val);
        c->expr.is_float = 0;
        return temp;
}

int zc_lower_expr_nullptr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    (void)ref;
    (void)arena;
    (void)node;
        int temp = zc_alloc_temp(c);
        ir_emit_mov_imm(c, temp, 0);
        c->expr.is_float = 0;
        return temp;
}

int zc_lower_expr_float(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    (void)ref;
    (void)arena;
    (void)node;
        /* C23 decimal literal: the BID pattern was computed at
         * scan time and interned in the quad_consts pool
         * (node->dec_idx, 1-based); the rvalue is the pattern in
         * the width's value form. */
        {
            TypeInfo *fl_ti = ast_node_get_typeinfo(c, node);
            int dw = zc_dec_width_ti(fl_ti);
            if (dw && zc_dec_active(c) && node->dec_idx != 0 &&
                node->dec_idx <= c->quad_const_count) {
                uint64_t lo = c->quad_consts[node->dec_idx - 1][0];
                uint64_t hi = c->quad_consts[node->dec_idx - 1][1];
                return zc_emit_dec_const(c, dw, lo, hi);
            }
        }
        /* __float128 literal (quad model): the correctly-rounded
         * binary128 pattern was computed at scan time and interned
         * in the quad_consts pool (node->quad_idx, 1-based); the
         * rvalue is the address of a rodata object holding it. */
        {
            TypeInfo *fl_ti = ast_node_get_typeinfo(c, node);
            if (fl_ti && zc_ti_is_quad(c, fl_ti) && node->quad_idx != 0 &&
                node->quad_idx <= c->quad_const_count) {
                uint64_t lo = c->quad_consts[node->quad_idx - 1][0];
                uint64_t hi = c->quad_consts[node->quad_idx - 1][1];
                int addr = zc_emit_f128_const(c, lo, hi);
                c->expr.is_float = 0;
                return addr;
            }
        }
        /* C99 6.2.5p10: an imaginary floating literal (`1.0iF`) is the
         * complex value 0 + v*i (value in the imaginary part).
         * Materialize an address-form complex object: (0.0, val). */
        if (node->flags & 8u) {
            /* 734: 1.0iL is _Complex long double (16B stride) except
             * where long double is double (AAPCS32). */
            /* Sprint 1430: Qi/f128i parts are binary128 (16B stride). */
            bool quad_cx = (node->flags & 128u) ||
                           ((node->flags & 32u) && !(node->flags & 1u));
            size_t cesz = quad_cx ? 16 :
                          (node->flags & 1u) ? 4 :
                          ((node->flags & 2u) && !zc_long_double_is_double(c)) ? 16 : 8;
            c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
            c->loc.stack_frame = (c->loc.stack_frame + (int32_t)(cesz * 2) + 7) & ~7;
            int32_t coff = c->loc.stack_frame;
            double val = node->float_val;
        {   /* a float literal is a single-precision value: round it once here */
            TypeInfo *lit_ti = ast_node_get_typeinfo(c, node);
            if (lit_ti && lit_ti->kind == TYPE_KIND_FLOAT) val = (double)(float)val;
        }
            size_t pad = (8 - (c->out.rodata_section.length % 8)) % 8;
            if (pad) { uint8_t z8[8] = {0}; zero_cc_buf_put_bytes(&c->out.rodata_section, z8, pad); }
            size_t ro_off = c->out.rodata_section.length;
            zero_cc_buf_put_bytes(&c->out.rodata_section, &val, sizeof(double));
            int ca = zc_alloc_temp(c);
            ir_emit_lea(c, ca, BE(c)->fp_reg, -coff);
            int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)cesz);
            int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, ca, o2);
            if ((zc_rv_cx_quad_storage(c, cesz) || quad_cx) && node->quad_idx && node->quad_idx <= c->quad_const_count) {
                const uint64_t *bits = c->quad_consts[node->quad_idx - 1];
                zc_copy_quad_obj(c, zc_emit_f128_const(c, 0, 0), ca);
                zc_copy_quad_obj(c, zc_emit_f128_const(c, bits[0], bits[1]), a2);
                c->expr.is_float = 0;
                return ca;
            }
            int zr = zc_alloc_temp(c);
            ir_emit_fmov_imm(c, (uint32_t)zr, (int64_t)zc_rodata_double_offset(c, 0.0));
            int vv = zc_alloc_temp(c);
            ir_emit_fmov_imm(c, (uint32_t)vv, (int64_t)ro_off);
            if (zc_rv_cx_quad_storage(c, cesz) || quad_cx) {
                zc_cx_store_fp_part(c, ca, zr, cesz, 0);
                zc_cx_store_fp_part(c, a2, vv, cesz, 0);
            } else if (cesz == 4) {
                ir_emit_vstoress(c, (uint32_t)ca, (uint32_t)zr);
                ir_emit_vstoress(c, (uint32_t)a2, (uint32_t)vv);
            } else {
                ir_emit_fstore(c, (uint32_t)zr, TEMP_NONE, -coff);
                ir_emit_fstore(c, (uint32_t)vv, TEMP_NONE, -coff + (int)cesz);
                if (cesz == 16) { /* zero the 16B halves' padding */
                    ir_emit_fstore(c, (uint32_t)zr, TEMP_NONE, -coff + 8);
                    ir_emit_fstore(c, (uint32_t)zr, TEMP_NONE, -coff + 24);
                }
            }
            c->expr.is_float = 0;
            return ca;
        }
        /* Float literals: store in rodata and load via RIP-relative addressing.
         * A double must be 8-byte aligned in .rodata (AArch64 LDR D requires 8-
         * byte alignment; equally required on x86-64), so pad to the next 8-byte
         * boundary before emitting it. (Sprint 41) */
        double val = node->float_val;
        {   /* a float literal is a single-precision value: round it once here */
            TypeInfo *lit_ti = ast_node_get_typeinfo(c, node);
            if (lit_ti && lit_ti->kind == TYPE_KIND_FLOAT) val = (double)(float)val;
        }
        size_t pad = (8 - (c->out.rodata_section.length % 8)) % 8;
        if (pad) { uint8_t z8[8] = {0}; zero_cc_buf_put_bytes(&c->out.rodata_section, z8, pad); }
        size_t rodata_offset = c->out.rodata_section.length;
        zero_cc_buf_put_bytes(&c->out.rodata_section, &val, sizeof(double));
        int temp = zc_alloc_temp(c);
        ir_emit_fmov_imm(c, (uint32_t)temp, (int64_t)rodata_offset);
        c->expr.is_float = 1;
        return temp;
}

int zc_lower_expr_string(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    (void)ref;
    (void)arena;
    (void)node;
        int temp = zc_alloc_temp(c);
        if (node->s.str) {
            size_t len = node->s_len; /* may contain embedded NULs */
            size_t width = zc_ast_string_width(node);
            while (c->out.rodata_section.length % width != 0)
                zero_cc_emit_u8(&c->out.rodata_section, 0);
            size_t rodata_offset = c->out.rodata_section.length;
            uint32_t zero = 0;
            zero_cc_buf_put_bytes(&c->out.rodata_section, node->s.str, len);
            zero_cc_buf_put_bytes(&c->out.rodata_section, &zero, width);
            ir_emit_lea_rip(c, temp, rodata_offset);
        } else {
            ir_emit_mov_imm(c, temp, 0);
        }
        c->expr.is_float = 0;
        return temp;
}

int zc_lower_expr_label_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    (void)ref;
    (void)arena;
    (void)node;
        /* Cross-scope `&&label` (nested function taking the address of
         * an ANCESTOR function's label - c-torture 920415-1): the
         * label's OP_LABEL is emitted in the ancestor's MC pass, so
         * carry the owner's function index; the MC layer resolves the
         * text offset through user_label_offsets (same table as
         * OP_NONLOCAL_GOTO). */
        ZeroCCFunction *cur_la = &c->syms.functions[c->lowering.current_func_idx];
        bool la_own = false;
        for (int li = 0; li < cur_la->nl_label_count; li++) {
            if (cur_la->nl_labels[li] && strcmp(cur_la->nl_labels[li], node->s.str) == 0) {
                la_own = true;
                break;
            }
        }
        int la_owner_fn = 0;   /* 1-based owner fn index; 0 = current function */
        uint16_t la_lbl = 0;
        bool la_found_ancestor = false;
        if (cur_la->is_nested && !la_own) {
            size_t la_chain[64];
            int la_n = 0;
            for (size_t ai = cur_la->nested_enclosing_fn_idx;
                 ai != (size_t)-1 && la_n < 64; ) {
                la_chain[la_n++] = ai;
                if (!c->syms.functions[ai].is_nested) break;
                ai = c->syms.functions[ai].nested_enclosing_fn_idx;
            }
            for (int ci = 0; ci < la_n && !la_found_ancestor; ci++) {
                ZeroCCFunction *af = &c->syms.functions[la_chain[ci]];
                for (int li = 0; li < af->nl_label_count; li++) {
                    if (!af->nl_labels[li] || strcmp(af->nl_labels[li], node->s.str) != 0) continue;
                    la_found_ancestor = true;
                    la_owner_fn = (int)la_chain[ci] + 1; /* 1-based: 0 = local */
                    la_lbl = af->nl_label_ir[li];
                    break;
                }
            }
        }
        if (!la_found_ancestor) {
            la_lbl = get_or_create_user_ir_label(c, node->s.str);
        }
        int temp = zc_alloc_temp(c);
        ir_emit_lea_label_owner(c, (uint32_t)temp, la_lbl, la_owner_fn);
        c->expr.is_float = 0;
        return temp;
}
