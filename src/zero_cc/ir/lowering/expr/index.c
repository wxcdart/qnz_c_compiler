/* AST Lowering - expression cases split out of lower_expr_body (Sprint 381) */

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/expr_internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"

int zc_lower_expr_index(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    (void)ref;
    (void)arena;
    (void)node;
        TypeInfo *elem_ti = ast_node_get_typeinfo(c, node);
        /* An array result decays to its address. Its first bytes are
         * element data, not a scalar value for the aggregate fold. */
        if (c->lto_mode && c->lto_ctx &&
            !(elem_ti && elem_ti->kind == TYPE_KIND_ARRAY)) {
            ZeroCCGlobalVar *agv = NULL;
            ZeroCCCompiler *aotu = NULL;
            int64_t aoff = 0;
            size_t asz = 0;
            if (zero_cc_lto_eval_aggregate_access((const ZeroCCLTOContext *)c->lto_ctx, c, NULL, arena, ref,
                                                 &agv, &aotu, &aoff, &asz, 0)) {
                int64_t const_val = 0;
                if (zero_cc_lto_read_const_global_bytes(agv, aotu, aoff, asz, &const_val)) {
                    int temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, temp, const_val);
                    c->expr.is_float = 0;
                    c->expr.is_128 = 0;
                    c->expr.is_64 = (asz == 8);
                    return temp;
                }
            }
        }
        /* Array indexing: base[index] */
        int array_temp = lower_expr(c, arena, node->left);
        int index_temp = lower_expr(c, arena, node->right);

        /* Determine element size */
        size_t elem_size = 4;
        if (elem_ti) {
            elem_size = type_size(elem_ti);
        } else {
            ZeroCCASTNode *ln = zero_cc_ast_get(arena, node->left);
            if (ln && ln->tag == NODE_IDENT) {
                const ZeroCCType *zt = find_ident_zero_type(c, ln->s.str);
                if (zt && zt->base && zt->base->size > 0) {
                    elem_size = zt->base->size;
                }
            } else if (ln && ln->tag == NODE_STRING) {
                elem_size = zc_ast_string_width(ln);
            } else if (ln && ln->tag == NODE_COMPOUND_LIT) {
                ZeroCCSym *sym = lowering_local_sym(c, ln, ln->s.str); /* index-based: name lookup misses post-bound __clit syms */
                if (sym && sym->type.base && sym->type.base->size > 0) {
                    elem_size = sym->type.base->size;
                }
            }
        }
        if (elem_size == 0) elem_size = 4;
        /* Mirror-form subscript `int[(ptr)]` (C a[b] == *(a+b) ==
         * b[a]): the pointer is the index operand - the integer base
         * is an element offset scaled by the pointee size (see the
         * lvalue-addr path for the pr22061-1 explanation). */
        bool mirror_form = false;
        size_t mirror_esz = 1;
        {
            TypeInfo *idx_ti = ast_node_get_typeinfo(c, zero_cc_ast_get(arena, node->right));
            mirror_form = (idx_ti != NULL && idx_ti->kind == TYPE_KIND_POINTER);
            if (mirror_form && elem_ti &&
                elem_ti->kind != TYPE_KIND_VOID && type_size(elem_ti) > 0)
                mirror_esz = type_size(elem_ti);
        }
        /* GNU variably-modified struct element: the element stride is
         * the RUNTIME object size (the static size is only a 2-element
         * placeholder), so scale the index by a computed size. */
        const ZeroCCType *vla_et = NULL;
        if (!mirror_form && elem_ti &&
            (elem_ti->kind == TYPE_KIND_STRUCT || elem_ti->kind == TYPE_KIND_UNION) &&
            elem_ti->details.record.is_vla_struct && elem_ti->details.record.tag) {
            ZeroCCType *reg = zero_cc_find_struct(c, elem_ti->details.record.tag);
            if (reg) vla_et = zc_find_vla_struct(reg);
        }
        if (vla_et && !vla_et->members && vla_et->struct_name[0]) {
            ZeroCCType *reg = zero_cc_find_struct(c, vla_et->struct_name);
            if (reg) vla_et = reg;
        }

        ZeroCCSym *vla_2d_sym = NULL;
        {
            ZeroCCASTNode *ln = zero_cc_ast_get(arena, node->left);
            if (ln && ln->tag == NODE_IDENT) {
                ZeroCCSym *ls = zero_cc_find_local(c, ln->s.str);
                if (ls && ls->is_vla && ls->type.base && ls->type.base->tag == TYPE_ARRAY && ls->type.base->is_vla) {
                    vla_2d_sym = ls;
                }
            }
        }

        int scaled_index;
        if (mirror_form) {
            scaled_index = TEMP_NONE; /* addr = index + scaled BASE below */
        } else if (vla_2d_sym) {
            int stride_temp = zc_alloc_temp(c);
            if (vla_2d_sym->is_param && vla_2d_sym->vla_slot_off > 0) {
                /* VLA PARAMETER: entry stores the raw innermost dim in
                 * vla_slot_off; row stride = dim * leaf element size
                 * (c-torture pr22061-1: `char a[2][N]`). */
                ir_emit_load(c, stride_temp, BE(c)->fp_reg, -vla_2d_sym->vla_slot_off);
                const ZeroCCType *leaf = vla_2d_sym->type.base;
                while (leaf && leaf->tag == TYPE_ARRAY) leaf = leaf->base;
                size_t leaf_sz = (leaf && leaf->size > 0) ? leaf->size : 1;
                if (leaf_sz != 1) {
                    int ls_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, ls_temp, (int32_t)leaf_sz);
                    int s2 = zc_alloc_temp(c);
                    ir_emit_mul(c, s2, stride_temp, ls_temp);
                    stride_temp = s2;
                }
            } else {
                ir_emit_load(c, stride_temp, BE(c)->fp_reg, -(vla_2d_sym->stack_offset - 16));
            }
            scaled_index = zc_alloc_temp(c);
            ir_emit_mul(c, scaled_index, index_temp, stride_temp);
        } else if (vla_et) {
            int sz_temp = zc_alloc_temp(c);
            ASTRef esz = zc_vla_struct_size_ast(arena, (ZeroCCASTArena *)c->tu_ast_arena, vla_et, vla_et->struct_name);
            if (esz != AST_NULL) sz_temp = lower_expr(c, arena, esz);
            else ir_emit_mov_imm(c, sz_temp, (int32_t)elem_size);
            scaled_index = zc_alloc_temp(c);
            ir_emit_mul(c, scaled_index, index_temp, sz_temp);
        } else if (elem_size == 1) {
            scaled_index = index_temp;
        } else if (elem_size == 2 || elem_size == 4 || elem_size == 8 || elem_size == 16) {
            int shift = (elem_size == 2) ? 1 : ((elem_size == 4) ? 2 : ((elem_size == 8) ? 3 : 4));
            int sh_temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, sh_temp, shift);
            scaled_index = zc_alloc_temp(c);
            ir_emit_shl(c, scaled_index, index_temp, sh_temp);
        } else {
            int sz_temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, sz_temp, (int32_t)elem_size);
            scaled_index = zc_alloc_temp(c);
            ir_emit_mul(c, scaled_index, index_temp, sz_temp);
        }

        int addr_temp = zc_alloc_temp(c);
        if (mirror_form) {
            int base_scaled = array_temp;
            if (mirror_esz != 1) {
                if (mirror_esz == 2 || mirror_esz == 4 || mirror_esz == 8 || mirror_esz == 16) {
                    int shift = (mirror_esz == 2) ? 1 : ((mirror_esz == 4) ? 2 : ((mirror_esz == 8) ? 3 : 4));
                    int sh_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, sh_temp, shift);
                    base_scaled = zc_alloc_temp(c);
                    ir_emit_shl(c, base_scaled, array_temp, sh_temp);
                } else {
                    int sz_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, sz_temp, (int32_t)mirror_esz);
                    base_scaled = zc_alloc_temp(c);
                    ir_emit_mul(c, base_scaled, array_temp, sz_temp);
                }
            }
            ir_emit_add(c, addr_temp, index_temp, base_scaled);
        } else {
            ir_emit_add(c, addr_temp, array_temp, scaled_index);  /* addr = base + scaled_index */
        }

        if (elem_ti && (type_is_array(elem_ti) || elem_ti->kind == TYPE_KIND_STRUCT || elem_ti->kind == TYPE_KIND_UNION || elem_ti->kind == TYPE_KIND_COMPLEX || type_is_vector(elem_ti) || (zc_ti_is_quad(c, elem_ti)) || (elem_ti->is_decimal && elem_ti->dec_width == 128 && zc_dec_active(c)))) {
            /* Array element is an array (e.g. a[i] in a[i][j]) or a struct/union/complex (e.g. p[i][j] in p[i][j].x).
             * In C, array expressions decay to pointers to their elements, and composite elements
             * in lvalue/member contexts need the address directly without loading. */
            c->expr.is_float = 0;
            return addr_temp;
        }
        if (!elem_ti) {
            ZeroCCASTNode *ln = zero_cc_ast_get(arena, node->left);
            if (ln && ln->tag == NODE_IDENT) {
                const ZeroCCType *zt = find_ident_zero_type(c, ln->s.str);
                if (zt && zt->base && zero_cc_type_is_complex(zt->base)) {
                    c->expr.is_float = 0;
                    return addr_temp;
                }
            }
        }

        bool is_elem_float = false;
        if (elem_ti && type_is_floating(elem_ti)) {
            is_elem_float = true;
        } else {
            ZeroCCASTNode *ln = zero_cc_ast_get(arena, node->left);
            if (ln && ln->tag == NODE_IDENT) {
                const ZeroCCType *zt = find_ident_zero_type(c, ln->s.str);
                if (zt && zt->base && (zt->base->tag == TYPE_FLOAT || zt->base->tag == TYPE_DOUBLE)) {
                    is_elem_float = true;
                }
            }
        }

        zc_emit_asan_access(c, (uint32_t)addr_temp, (uint32_t)elem_size, 0);
        int result_temp = zc_alloc_temp(c);
        if (elem_ti && elem_ti->is_decimal && elem_ti->dec_width == 32 && zc_dec_active(c)) {
            /* _Decimal32 element: raw BID pattern load. */
            ir_emit_load_32(c, result_temp, addr_temp);
            c->expr.is_float = 0;
        } else if (is_elem_float) {
            if (elem_size == 4) {
                ir_emit_vloadss(c, (uint32_t)result_temp, (uint32_t)addr_temp);
            } else {
                ir_emit_vloadsd(c, (uint32_t)result_temp, (uint32_t)addr_temp);
            }
            c->expr.is_float = 1;
        } else if (elem_size == 16 || (elem_ti && elem_ti->kind == TYPE_KIND_INT128)) {
            if (zc_target_is_32bit(c) && elem_ti && elem_ti->kind == TYPE_KIND_INT128)
                ir_emit_mov_reg(c, result_temp, addr_temp);
            else ir_emit_load128(c, result_temp, addr_temp);
            c->expr.is_float = 0;
            c->expr.is_128 = 1;
        } else if (zc_target_is_32bit(c) &&
                   (elem_size == 8 || (elem_ti && elem_ti->kind == TYPE_KIND_LONG))) {
            ir_emit_load64(c, result_temp, addr_temp, 0);
            c->expr.is_float = 0;
            c->expr.is_64 = 1;
        } else {
            if (elem_size == 1) {
                ir_emit_load_byte(c, result_temp, addr_temp);
            } else if (elem_size == 2) {
                ir_emit_load_16(c, result_temp, addr_temp);
            } else if (elem_size == 4) {
                ir_emit_load_32(c, result_temp, addr_temp);
            } else {
                ir_emit_deref(c, result_temp, addr_temp);
            }
            lower_extend_narrow(c, result_temp, elem_ti);
            if (!elem_ti) {
                ZeroCCASTNode *ln = zero_cc_ast_get(arena, node->left);
                if (ln && ln->tag == NODE_IDENT) {
                    const ZeroCCType *zt = find_ident_zero_type(c, ln->s.str);
                    if (zt && zt->base) {
                        zero_cc_emit_int_extend(c, result_temp, zt->base);
                    }
                }
            }
            c->expr.is_float = 0;
        }
        return result_temp;
}
