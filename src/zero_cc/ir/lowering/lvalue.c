/* AST Lowering - Lvalue Address Resolution & Aggregate Copy Helpers
 *
 * Extracted from lowering/expr.c.
 */

#include <stdio.h>
#include <string.h>

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"

/* C99 6.3.1.5 integer -> floating conversion, u64-aware (see header). */
int zc_emit_int_to_double(ZeroCCCompiler *c, int src_temp, const TypeInfo *src_ti) {
    return zc_emit_int_to_fp(c, src_temp, src_ti, false);
}

bool zc_node_is_f32(ZeroCCCompiler *c, const ZeroCCASTNode *n) {
    TypeInfo *t = n ? ast_node_get_typeinfo(c, n) : NULL;
    return t && t->kind == TYPE_KIND_FLOAT;
}

bool zc_node_is_64bit(ZeroCCCompiler *c, const ZeroCCASTNode *n) {
    TypeInfo *t = n ? ast_node_get_typeinfo(c, n) : NULL;
    return t && type_size(t) == 8;
}

/* True when the node's integer value is at most 32 bits wide (not 64 or 128). */
bool zc_node_int_fits_32(ZeroCCCompiler *c, const ZeroCCASTNode *n) {
    TypeInfo *t = n ? ast_node_get_typeinfo(c, n) : NULL;
    return !t || type_size(t) <= 4;
}

static int zc_emit_int_to_fp_raw(ZeroCCCompiler *c, int src_temp, const TypeInfo *src_ti, bool to_f32);

/* Integer -> float/double. For a float destination the value is also rounded
 * to single precision here (the scalar FP model holds floats as doubles, and
 * an int64 that float cannot represent must be rounded to float BEFORE it is
 * used in arithmetic, as C requires; the jam in the raw conversion keeps the
 * double step from double-rounding). */
int zc_emit_int_to_fp(ZeroCCCompiler *c, int src_temp, const TypeInfo *src_ti, bool to_f32) {
    if (src_ti && type_size(src_ti) == 16 && src_ti->kind == TYPE_KIND_INT128)
        return zc_emit_128_to_fp(c, src_temp, type_is_unsigned(src_ti), to_f32);
    int r = zc_emit_int_to_fp_raw(c, src_temp, src_ti, to_f32);
    if (!to_f32) return r;
    int ss = zc_alloc_temp(c);
    ir_emit_cvtsd2ss(c, (uint32_t)ss, (uint32_t)r);
    int sd = zc_alloc_temp(c);
    ir_emit_cvtss2sd(c, (uint32_t)sd, (uint32_t)ss);
    c->expr.is_float = 1;
    return sd;
}

static int zc_emit_int_to_fp_raw(ZeroCCCompiler *c, int src_temp, const TypeInfo *src_ti, bool to_f32) {
    if (zc_target_is_32bit(c)) return zc_wide32_int_to_fp(c, src_temp, src_ti);
    bool u64 = src_ti && type_size(src_ti) == 8 &&
               ((src_ti->kind == TYPE_KIND_LONG && (src_ti->modifiers & TYPE_MOD_UNSIGNED) != 0) ||
                src_ti->kind == TYPE_KIND_POINTER ||
                (src_ti->modifiers & TYPE_MOD_UNSIGNED) != 0);
    int fp_res = zc_alloc_temp(c);
    if (!u64) {
        if (to_f32 && src_ti && type_size(src_ti) == 8) src_temp = lower_int64_jam_for_float(c, src_temp);
        ir_emit_cvtsi2sd(c, (uint32_t)fp_res, (uint32_t)src_temp);
        c->expr.is_float = 1;
        return fp_res;
    }
    int zero_temp = zc_alloc_temp(c);
    ir_emit_mov_imm(c, zero_temp, 0);
    int is_ge = zc_alloc_temp(c);
    ir_emit_cmp(c, src_temp, zero_temp);
    ir_emit_cond_set(c, is_ge, CC_GE);
    uint16_t neg_label = c->ir.next_label++;
    uint16_t done_label = c->ir.next_label++;
    ir_emit_je(c, (uint32_t)is_ge, neg_label);
    ir_emit_cvtsi2sd(c, (uint32_t)fp_res, (uint32_t)(to_f32 ? lower_int64_jam_for_float(c, src_temp) : src_temp));
    ir_emit_jmp(c, done_label);
    ir_emit_label(c, neg_label);
    int one_temp = zc_alloc_temp(c);
    ir_emit_mov_imm(c, one_temp, 1);
    int odd_temp = zc_alloc_temp(c);
    ir_emit_and(c, odd_temp, src_temp, one_temp);
    int shr_temp = zc_alloc_temp(c);
    ir_emit(c, (Instr){.op = OP_SHR, .temp_dest = shr_temp,
        .temp_src1 = src_temp, .temp_src2 = one_temp});
    int adj_temp = zc_alloc_temp(c);
    ir_emit_or(c, adj_temp, shr_temp, odd_temp);
    int half_d = zc_alloc_temp(c);
    if (to_f32) adj_temp = lower_int64_jam_for_float(c, adj_temp);
    ir_emit_cvtsi2sd(c, (uint32_t)half_d, (uint32_t)adj_temp);
    ir_emit_fadd(c, (uint32_t)fp_res, (uint32_t)half_d, (uint32_t)half_d);
    ir_emit_label(c, done_label);
    c->expr.is_float = 1;
    return fp_res;
}

int zc_emit_int_to_double_node(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, int src_temp, bool to_f32) {
    const ZeroCCASTNode *n = ref != AST_NULL ? zero_cc_ast_get(arena, ref) : NULL;
    TypeInfo *ti = n ? ast_node_get_typeinfo(c, n) : NULL;
    TypeInfo lit = {0};
    if (n && n->tag == NODE_INT && (n->flags & 0x1) && (n->flags & 0x6)) {
        lit.kind = TYPE_KIND_LONG; lit.modifiers = TYPE_MOD_UNSIGNED; ti = &lit;
    }
    return zc_emit_int_to_fp(c, src_temp, ti, to_f32);
}

int zc_rodata_double_offset(ZeroCCCompiler *c, double val) {
    size_t pad = (8 - (c->out.rodata_section.length % 8)) % 8;
    if (pad) {
        uint8_t z8[8] = {0};
        zero_cc_buf_put_bytes(&c->out.rodata_section, z8, pad);
    }
    size_t off = c->out.rodata_section.length;
    zero_cc_buf_put_bytes(&c->out.rodata_section, &val, sizeof(double));
    return (int)off;
}

int lower_member_chain_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *head) {
    ZeroCCASTNode *stack[128];
    int n = 0;
    ASTRef base_ref = AST_NULL;
    ZeroCCASTNode *curr = head;
    while (curr && curr->tag == NODE_MEMBER && n < 128) {
        stack[n++] = curr;
        base_ref = curr->left;
        curr = zero_cc_ast_get(arena, curr->left);
    }
    ZeroCCASTNode *base_node = curr;
    if (!base_node || n < 2) return TEMP_NONE;

    int addr = TEMP_NONE;
    bool generic_base = false;
    if (base_node->tag == NODE_IDENT) {
        ZeroCCSym *sym = zero_cc_find_local(c, base_node->s.str);
        ZeroCCGlobalVar *ggv = (sym && !sym->is_extern) ? NULL : find_global_var(c, base_node->s.str);
        if (sym && !sym->is_extern) {
            /* A scalar-replaced member has its own slot: start the walk
             * there, not at the unused contiguous object. */
            int slot = TEMP_NONE;
            if (sym->is_sroa) slot = zero_cc_sroa_member_offset(c, arena, stack[n - 2]->left);
            if (slot != TEMP_NONE) {
                addr = zc_alloc_temp(c);
                ir_emit_lea(c, addr, BE(c)->fp_reg, -slot);
                n--;
                base_node = NULL;
            } else {
                addr = zc_sym_addr(c, sym, 0);
            }
        } else if (ggv) {
            addr = zc_alloc_temp(c);
            ir_emit_global_addr(c, addr, ggv);
        } else {
            generic_base = true;
        }
    } else if (base_node->tag == NODE_COMPOUND_LIT) {
        (void)lower_expr(c, arena, base_ref);
        ZeroCCSym *sym = lowering_local_sym(c, base_node, base_node->s.str);
        if (sym) {
            addr = zc_alloc_temp(c);
            if (sym->is_static_local) {
                ir_emit_global_addr(c, addr, find_global_var(c, sym->static_global_name));
            } else {
                ir_emit_lea(c, addr, BE(c)->fp_reg, -sym->stack_offset);
            }
        } else {
            generic_base = true;
        }
    } else {
        generic_base = true;
    }

    if (generic_base) {
        bool innermost_is_ptr = (stack[n - 1]->flags & NODE_MEMBER_IS_ARROW) != 0;
        if (!innermost_is_ptr) {
            addr = zero_cc_lower_lvalue_addr(c, arena, base_ref);
        }
        if (addr == TEMP_NONE) {
            addr = lower_expr(c, arena, base_ref);
            if (!innermost_is_ptr) {
                addr = zc_record_materialize_addr(c, arena, base_ref, addr);
            }
        }
        if (addr == TEMP_NONE) return TEMP_NONE;
    }

    for (int i = n - 1; i >= 0 && addr != TEMP_NONE; i--) {
        ZeroCCASTNode *m = stack[i];
        int32_t off = (int32_t)m->aux.alt;
        bool skip_load = (generic_base && i == n - 1);
        bool is_arr_base = zc_is_array_base(c, arena, m, (i == n - 1) ? base_node : NULL);
        if ((m->flags & NODE_MEMBER_IS_ARROW) && !skip_load && !is_arr_base) {
            int ptr = zc_alloc_temp(c);
            ir_emit_deref(c, ptr, addr);
            addr = ptr;
        }
        if (off != 0) {
            int o = zc_alloc_temp(c);
            ir_emit_mov_imm(c, o, off);
            int na = zc_alloc_temp(c);
            ir_emit_add(c, na, addr, o);
            addr = na;
        }
    }
    return addr;
}

/* Return the positive frame offset of a scalar-replaced member slot,
 * or TEMP_NONE when the member lives in a contiguous object. */
int zero_cc_sroa_member_offset(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
    if (node && node->tag == NODE_MEMBER && !(node->flags & NODE_MEMBER_IS_ARROW)) {
        ZeroCCASTNode *base = zero_cc_ast_get(arena, node->left);
        if (base && base->tag == NODE_IDENT) {
            ZeroCCSym *sym = zero_cc_find_local(c, base->s.str);
            if (sym && sym->is_sroa) {
                int m_idx = -1;
                if (node->member_name) {
                    for (size_t m = 0; m < sym->type.member_count; m++) {
                        if (strcmp(node->member_name, sym->type.members[m].name) == 0) {
                            m_idx = (int)m;
                            break;
                        }
                    }
                }
                if (m_idx < 0) {
                    for (size_t m = 0; m < sym->type.member_count; m++) {
                        if (sym->type.members[m].offset == (size_t)node->aux.alt) {
                            m_idx = (int)m;
                            break;
                        }
                    }
                }
                if (m_idx >= 0 && m_idx < 16) {
                    return sym->sroa_offsets[m_idx];
                }
            }
        }
    }
    return TEMP_NONE;
}

/* A member of a scalar-replaced local struct lives in its own slot,
 * not at base+offset in the original object. */
int zero_cc_lower_lvalue_addr_sroa(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    int off = zero_cc_sroa_member_offset(c, arena, ref);
    if (off == TEMP_NONE) return zero_cc_lower_lvalue_addr(c, arena, ref);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, (uint32_t)addr, BE(c)->fp_reg, -off);
    return addr;
}

int zero_cc_lower_lvalue_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    if (ref == AST_NULL) return TEMP_NONE;
    ZeroCCASTNode *operand = zero_cc_ast_get(arena, ref);
    if (!operand) return TEMP_NONE;
    if (zc_reject_complex_x86_f128_value(c, ast_node_get_typeinfo(c, operand))) return TEMP_NONE;
    if (zc_reject_vm_stride(c, arena, operand)) return TEMP_NONE;

    if (operand->tag == NODE_IDENT) {
        ZeroCCSym *sym = zero_cc_find_local(c, operand->s.str);
        if (sym && !sym->is_extern) {
            if (sym->is_vla) {
                int addr_temp = zc_alloc_temp(c);
                ir_emit_load(c, addr_temp, BE(c)->fp_reg, -sym->stack_offset);
                return addr_temp;
            }
            return zc_sym_addr(c, sym, 0);
        }
        ZeroCCGlobalVar *gv = find_global_var(c, operand->s.str);
        if (gv) {
            int addr_temp = zc_alloc_temp(c);
            ir_emit_global_addr(c, addr_temp, gv);
            return addr_temp;
        }
        ZeroCCFunction *fn = zero_cc_resolve_callee(c, operand->s.str);
        if (!fn || !fn->is_nested) fn = zero_cc_find_function(c, operand->s.str);
        if (fn) {
            int addr_temp = zc_lower_fn_value(c, fn);
            if (addr_temp >= 0) return addr_temp;
            return -1;
        }
    } else if (operand->tag == NODE_COMPOUND_LIT) {
        (void)lower_expr(c, arena, ref);
        ZeroCCSym *sym = lowering_local_sym(c, operand, operand->s.str);
        if (sym) {
            int addr_temp = zc_alloc_temp(c);
            if (sym->is_static_local) {
                ir_emit_global_addr(c, addr_temp, find_global_var(c, sym->static_global_name));
            } else {
                ir_emit_lea(c, addr_temp, TEMP_NONE, -sym->stack_offset);
            }
            return addr_temp;
        }
    } else if (operand->tag == NODE_MEMBER) {
        int32_t member_offset = 0;
        int chain_depth = 0;
        ZeroCCASTNode *curr = operand;
        ZeroCCASTNode *innermost = operand;
        ASTRef base_ref = ref;
        while (curr && curr->tag == NODE_MEMBER) {
            member_offset += (int32_t)curr->aux.alt;
            chain_depth++;
            innermost = curr;
            base_ref = curr->left;
            curr = zero_cc_ast_get(arena, curr->left);
        }
        ZeroCCASTNode *base_node = curr;
        int addr_temp = zc_alloc_temp(c);
        if (chain_depth >= 2) {
            int ch = lower_member_chain_addr(c, arena, operand);
            if (ch != TEMP_NONE) return ch;
        }
        bool base_is_ptr = (innermost && (innermost->flags & NODE_MEMBER_IS_ARROW)) != 0;
        if (base_is_ptr && zc_is_array_base(c, arena, innermost, base_node)) base_is_ptr = false;
        if (!base_is_ptr && base_node && base_node->tag == NODE_IDENT) {
            ZeroCCSym *sym = zero_cc_find_local(c, base_node->s.str);
            if (sym && !sym->is_extern) {
                if (sym->is_vla_struct) {
                    int off_temp = TEMP_NONE;
                    const char *mname = innermost ? innermost->member_name : NULL;
                    const ZeroCCType *st = zc_find_vla_struct(&sym->type);
                    if (!st && sym->type.struct_name[0]) st = zero_cc_find_struct(c, sym->type.struct_name);
                    if (st && mname) {
                        ASTRef off_ast = zc_vla_struct_member_offset_ast(arena, (ZeroCCASTArena *)c->tu_ast_arena, st, st->struct_name, mname);
                        if (off_ast != AST_NULL) {
                            off_temp = lower_expr(c, arena, off_ast);
                        }
                    }
                    ir_emit_load(c, addr_temp, BE(c)->fp_reg, -sym->stack_offset);
                    if (off_temp != TEMP_NONE) {
                        int sum_temp = zc_alloc_temp(c);
                        ir_emit_add(c, sum_temp, addr_temp, off_temp);
                        return sum_temp;
                    } else if (member_offset != 0) {
                        int off_imm = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, off_imm, member_offset);
                        int sum_temp = zc_alloc_temp(c);
                        ir_emit_add(c, sum_temp, addr_temp, off_imm);
                        return sum_temp;
                    }
                    return addr_temp;
                }
                if (sym->is_capture_mirror) {
                    /* Sprint 579: member address inside the enclosing
                     * object, via the mirror pointer. */
                    return zc_sym_addr(c, sym, member_offset);
                }
                if (zc_sym_uses_data_section(sym)) {
                    ir_emit_mov_global(c, (uint32_t)addr_temp, sym->static_global_name);
                    if (member_offset != 0) {
                        int off_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, off_temp, member_offset);
                        int sum_temp = zc_alloc_temp(c);
                        ir_emit_add(c, sum_temp, addr_temp, off_temp);
                        return sum_temp;
                    }
                    return addr_temp;
                }
                int32_t total_offset = -sym->stack_offset + member_offset;
                ir_emit_lea(c, addr_temp, TEMP_NONE, total_offset);
                return addr_temp;
            }
            ZeroCCGlobalVar *bgv = find_global_var(c, base_node->s.str);
            if (bgv) {
                ir_emit_global_addr(c, addr_temp, bgv);
                if (member_offset != 0) {
                    int off_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, off_temp, member_offset);
                    int sum_temp = zc_alloc_temp(c);
                    ir_emit_add(c, sum_temp, addr_temp, off_temp);
                    addr_temp = sum_temp;
                }
                return addr_temp;
            }
        } else if (!base_is_ptr && base_node && base_node->tag == NODE_COMPOUND_LIT) {
            (void)lower_expr(c, arena, base_ref);
            ZeroCCSym *sym = lowering_local_sym(c, base_node, base_node->s.str);
            if (sym) {
                int32_t total_offset = -sym->stack_offset + member_offset;
                ir_emit_lea(c, addr_temp, TEMP_NONE, total_offset);
                return addr_temp;
            }
        }
        int base_ptr = TEMP_NONE;
        if (!base_is_ptr) {
            base_ptr = zero_cc_lower_lvalue_addr(c, arena, base_ref);
        }
        if (base_ptr == TEMP_NONE) {
            base_ptr = lower_expr(c, arena, base_ref);
            if (!base_is_ptr) {
                base_ptr = zc_record_materialize_addr(c, arena, base_ref, base_ptr);
            }
        }
        if (member_offset != 0) {
            int off_temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, off_temp, member_offset);
            ir_emit_add(c, addr_temp, base_ptr, off_temp);
        } else {
            ir_emit_mov_reg(c, addr_temp, base_ptr);
        }
        return addr_temp;
    } else if (operand->tag == NODE_INDEX) {
        int array_temp = lower_expr(c, arena, operand->left);
        int index_temp = lower_expr(c, arena, operand->right);
        size_t elem_size = 4;
        TypeInfo *elem_ti = ast_node_get_typeinfo(c, operand);
        if (elem_ti) {
            elem_size = type_size(elem_ti);
        } else {
            ZeroCCASTNode *ln = zero_cc_ast_get(arena, operand->left);
            if (ln && ln->tag == NODE_IDENT) {
                const ZeroCCType *zt = find_ident_zero_type(c, ln->s.str);
                if (zt && zt->base && zt->base->size > 0) {
                    elem_size = zt->base->size;
                }
            }
        }
        if (elem_size == 0) elem_size = 4;
        bool mirror_form = false;
        size_t mirror_esz = 1;
        {
            TypeInfo *idx_ti = ast_node_get_typeinfo(c, zero_cc_ast_get(arena, operand->right));
            mirror_form = (idx_ti != NULL && idx_ti->kind == TYPE_KIND_POINTER);
            if (mirror_form && elem_ti &&
                elem_ti->kind != TYPE_KIND_VOID && type_size(elem_ti) > 0)
                mirror_esz = type_size(elem_ti);
        }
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
        int vm_depth = 0;
        ZeroCCSym *vla_2d_sym = zc_vm_row_sym(c, arena, operand->left, &vm_depth);

        int scaled_index;
        if (mirror_form) {
            scaled_index = TEMP_NONE;
        } else if (vla_2d_sym) {
            int stride_temp = zc_emit_vm_row_stride(c, vla_2d_sym, vm_depth);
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
            ir_emit_add(c, addr_temp, array_temp, scaled_index);
        }
        return addr_temp;
    } else if (operand->tag == NODE_UNOP && (operand->aux.op == '*' || operand->aux.op == TK_STAR)) {
        int ptr_temp = lower_expr(c, arena, operand->left);
        if (c->opts.sanitize_null) {
            int pw = zc_target_is_32bit(c) ? 4 : 8;
            ir_emit(c, (Instr){.op = OP_OVF_TRAP, .temp_dest = (uint32_t)ptr_temp,
                .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                .imm = ZC_OVF_OP_NULL_PTR, .label_idx = 0, .width = (uint8_t)pw});
        }
        return ptr_temp;
    } else if (operand->tag == NODE_CALL) {
        ZeroCCASTNode *cal = zero_cc_ast_get(arena, operand->left);
        if (cal && cal->tag == NODE_IDENT && cal->s.str &&
            (strcmp(cal->s.str, "__real") == 0 ||
             strcmp(cal->s.str, "__real__") == 0 ||
             strcmp(cal->s.str, "__imag") == 0 ||
             strcmp(cal->s.str, "__imag__") == 0)) {
            bool is_imag = (cal->s.str[2] == 'i');
            ZeroCCASTNode *cx_node = zero_cc_ast_get(arena, operand->right);
            int addr = TEMP_NONE;
            if (c->opts.ext80_long_double && cx_node &&
                (cx_node->tag == NODE_IDENT || cx_node->tag == NODE_INDEX || cx_node->tag == NODE_MEMBER ||
                 (cx_node->tag == NODE_UNOP && cx_node->aux.op == TK_STAR)))
                addr = zero_cc_lower_lvalue_addr(c, arena, operand->right);
            if (addr == (int)TEMP_NONE) addr = lower_expr(c, arena, operand->right);
            if (!is_imag) return addr;
            TypeInfo *cx_ti = ast_node_get_typeinfo(c, cx_node);
            size_t esz = (cx_ti && cx_ti->kind == TYPE_KIND_COMPLEX && cx_ti->details.array.base)
                         ? type_size(cx_ti->details.array.base) : 8;
            if (!cx_ti && cx_node && cx_node->tag == NODE_IDENT) {
                ZeroCCSym *sym = zero_cc_find_local(c, cx_node->s.str);
                if (sym && zero_cc_type_is_complex(&sym->type) && sym->type.base)
                    esz = sym->type.base->size;
                else {
                    ZeroCCGlobalVar *gv = find_global_var(c, cx_node->s.str);
                    if (gv && zero_cc_type_is_complex(&gv->type) && gv->type.base)
                        esz = gv->type.base->size;
                }
            }
            if (esz != 1 && esz != 2 && esz != 4 && esz != 8 && esz != 16) esz = 8; /* LD stride 16 */
            int off = zc_alloc_temp(c);
            ir_emit_mov_imm(c, off, (int)esz);
            int la = zc_alloc_temp(c);
            ir_emit_add(c, la, addr, off);
            return la;
        }
    }
    return TEMP_NONE;
}

void zero_cc_emit_struct_copy_to_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                      int dst_addr, size_t struct_sz,
                                      ASTRef rhs_ref, int rhs_temp) {
    /* Sprint 424: chunk by the target word (4 bytes on 32-bit) - the pointer-sized
     * load/store of an 8-byte chunk dropped every odd word on riscv32/aarch32. */
    const size_t csz = zc_target_is_32bit(c) ? 4 : 8;
    int num_chunks = (int)((struct_sz + csz - 1) / csz);
    ZeroCCASTNode *rnode = zero_cc_ast_get(arena, rhs_ref);
    ZeroCCSym *src_sym = (rnode && rnode->tag == NODE_IDENT) ? zero_cc_find_local(c, rnode->s.str) : NULL;
    /* Sprint 450: a compound-literal RHS lives in its own frame slot;
     * copying chunk-wise from the slot is exact on 32-bit targets,
     * where the value-form temp holds only the first word (and the
     * VREG_2 second chunk does not exist). */
    if (!src_sym && rnode && rnode->tag == NODE_COMPOUND_LIT)
        src_sym = lowering_local_sym(c, rnode, rnode->s.str);
    ZcRecordRepr rhs_repr = zc_record_expr_repr(c, arena, rhs_ref);
    bool rhs_is_struct_addr = (rhs_repr.kind == ZC_REPR_ADDR);
    bool rhs_is_vec_addr = ast_expr_is_vector_addr(c, arena, rhs_ref);
    bool src_is_vec = src_sym && src_sym->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&src_sym->type);

    {
        if (rnode && rnode->tag == NODE_CALL && rhs_repr.kind == ZC_REPR_REG_PAIR &&
            struct_sz > 8 && struct_sz <= 16 && !src_sym && !zc_target_is_32bit(c)) {
            int pair0 = zc_alloc_temp(c);
            ir_emit_mov_reg(c, pair0, VREG_0);
            int pair1 = zc_alloc_temp(c);
            int reg2 = zc_target_ret_vec_hi(c);
            ir_emit_mov_reg(c, pair1, reg2);
            if (struct_sz >= 8) ir_emit_store_64(c, pair0, dst_addr);
            else if (struct_sz >= 4) ir_emit_store_32(c, pair0, dst_addr);
            else if (struct_sz >= 2) ir_emit_store_16(c, pair0, dst_addr);
            else ir_emit_store_byte(c, pair0, dst_addr);
            if (struct_sz > 8) {
                int off_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, off_t, 8);
                int cur_dst = zc_alloc_temp(c);
                ir_emit_add(c, cur_dst, dst_addr, off_t);
                size_t rem = struct_sz - 8;
                if (rem >= 8) ir_emit_store_64(c, pair1, cur_dst);
                else zc_store_low_bytes(c, pair1, cur_dst, rem);
            }
            return;
        }
    }

    for (int i = 0; i < num_chunks; i++) {
        size_t rem = struct_sz - (size_t)i * csz;
        int ch_val = zc_alloc_temp(c);
        int cur_dst = dst_addr;
        if (i > 0) {
            int off_t = zc_alloc_temp(c);
            ir_emit_mov_imm(c, off_t, (int)(i * csz));
            cur_dst = zc_alloc_temp(c);
            ir_emit_add(c, cur_dst, dst_addr, off_t);
        }
        if (src_sym && (src_sym->type.tag == TYPE_STRUCT || src_sym->type.tag == TYPE_UNION)) {
            zc_sym_load(c, src_sym, (int)(i * csz), ch_val); /* Sprint 579 mirror */
        } else if (src_is_vec) {
            zc_sym_load(c, src_sym, (int)(i * csz), ch_val);
        } else if (rhs_is_struct_addr || rhs_is_vec_addr) {
            int cur_src = rhs_temp;
            if (i > 0) {
                int off_t = zc_alloc_temp(c);
                ir_emit_mov_imm(c, off_t, (int)(i * csz));
                cur_src = zc_alloc_temp(c);
                ir_emit_add(c, cur_src, rhs_temp, off_t);
            }
            if (rem >= csz) ir_emit_deref(c, ch_val, cur_src);
            else if (rem >= 4) ir_emit_load_32(c, ch_val, cur_src);
            else if (rem >= 2) ir_emit_load_16(c, ch_val, cur_src);
            else ir_emit_load_byte(c, ch_val, cur_src);
        } else if (i == 0) {
            ch_val = rhs_temp;
        } else if (i == 1 && struct_sz <= 16) {
            int reg2 = zc_target_ret_vec_hi(c);
            int ch2 = zc_alloc_temp(c);
            ir_emit_mov_reg(c, ch2, reg2);
            ch_val = ch2;
        }
        if (rem >= csz) {
            if (csz == 4) ir_emit_store_32(c, ch_val, cur_dst); else ir_emit_store_64(c, ch_val, cur_dst);
        } else if (rem == 4 || rem == 2 || rem == 1) {
            if (rem == 4) ir_emit_store_32(c, ch_val, cur_dst);
            else if (rem == 2) ir_emit_store_16(c, ch_val, cur_dst);
            else ir_emit_store_byte(c, ch_val, cur_dst);
        } else if ((src_sym && (src_sym->type.tag == TYPE_STRUCT || src_sym->type.tag == TYPE_UNION)) || src_is_vec) {
            int tail_a = zc_sym_addr(c, src_sym, (int)(i * csz));
            for (size_t b = 0; b < rem; b++) {
                int sv = zc_alloc_temp(c);
                int sa = tail_a;
                int da = cur_dst;
                if (b) {
                    int t = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, t, (int)b);
                    sa = zc_alloc_temp(c);
                    ir_emit_add(c, sa, tail_a, t);
                    int t2 = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, t2, (int)b);
                    da = zc_alloc_temp(c);
                    ir_emit_add(c, da, cur_dst, t2);
                }
                ir_emit_load_byte(c, sv, sa);
                ir_emit_store_byte(c, sv, da);
            }
        } else if (rhs_is_struct_addr || rhs_is_vec_addr) {
            for (size_t b = 0; b < rem; b++) {
                int sv = zc_alloc_temp(c);
                int sa = rhs_temp;
                size_t soff = (size_t)((int)(i * csz) + b);
                if (soff) {
                    int t = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, t, (int)soff);
                    sa = zc_alloc_temp(c);
                    ir_emit_add(c, sa, rhs_temp, t);
                }
                ir_emit_load_byte(c, sv, sa);
                int da = cur_dst;
                if (b) {
                    int t = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, t, (int)b);
                    da = zc_alloc_temp(c);
                    ir_emit_add(c, da, cur_dst, t);
                }
                ir_emit_store_byte(c, sv, da);
            }
        } else {
            zc_store_low_bytes(c, ch_val, cur_dst, rem);
        }
    }
}

void zero_cc_emit_vla_struct_copy(ZeroCCCompiler *c, int dst_addr, int src_addr, int size_temp) {
    if (!zero_cc_find_function(c, "memcpy") && c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
        ZeroCCFunction *fn = &c->syms.functions[c->syms.function_count++];
        memset(fn, 0, sizeof(*fn));
        snprintf(fn->name, sizeof(fn->name), "%s", "memcpy");
        fn->is_prototype = true;
    }
    int arg_temps[3] = { dst_addr, src_addr, size_temp };
    ir_emit_call(c, "memcpy");

    if (ir_get_count(c) > 0) {
        Instr *li = (Instr*)&ir_get_buffer(c)[ir_get_count(c) - 1];
        li->temp_dest = 3;
        li->temp_src1 = (uint32_t)arg_temps[0];
        li->temp_src2 = (uint32_t)arg_temps[1];
        li->imm = IR_CALL_ARG01_REG;
        li->cond = 0;
        li->width = 0;
        ir_emit_call_arg(c, (uint32_t)arg_temps[2], 0, 255);
    }
}

/* Register a zero_rt helper as an external function so the AOT object emits
 * it as a symbol (a call target absent from the TU symbol table resolves to
 * symbol index 0 -> `call 0 <link_error>`; the JIT resolves it via dlsym). */
void zc_register_rt_helper(ZeroCCCompiler *c, const char *fn) {
    if (c->syms.function_count < ZERO_CC_MAX_FUNCTIONS &&
        !zero_cc_find_function(c, fn)) {
        ZeroCCFunction *zfn = &c->syms.functions[c->syms.function_count++];
        memset(zfn, 0, sizeof(*zfn));
        snprintf(zfn->name, sizeof(zfn->name), "%s", fn);
        zfn->text_offset = 0;
        zfn->returns_struct = false;
        zfn->ret_struct_sz = 0;
        zfn->is_prototype = true;
        zfn->has_prototype = false;
        zfn->is_external = true;
        zfn->is_variadic = false;
    }
}

/* Keep existing per-ISA inline checks except in bundled native code,
 * where ranges can cross from an addressable granule into a heap redzone. */
void zc_emit_asan_access(ZeroCCCompiler *c, uint32_t addr, uint32_t size, int is_write) {
    if (!c->opts.bundled_asan) {
        ir_emit_asan_check(c, addr, size, is_write);
        return;
    }
    const char *fn = "__zc_asan_check_range";
    zc_register_rt_helper(c, fn);
    uint32_t count = (uint32_t)zc_alloc_temp(c);
    uint32_t write = (uint32_t)zc_alloc_temp(c);
    ir_emit_mov_imm(c, count, size);
    ir_emit_mov_imm(c, write, is_write);
    ir_emit(c, (Instr){.op = OP_CALL, .temp_dest = 3, .temp_src1 = addr,
                       .temp_src2 = count, .imm = IR_CALL_ARG01_REG,
                       .imm64 = (int64_t)(intptr_t)fn});
    ir_emit_call_arg(c, write, 0, 255);
}

/* Call a zero_rt helper taking four 64-bit integer args in the normal
 * integer-arg registers; results come back in VREG_0 (and VREG_2). */
void zc_emit_rt_call_4int(ZeroCCCompiler *c, const char *fn, const int at[4]) {
    zc_register_rt_helper(c, fn);
    ir_emit_call(c, fn);

    if (ir_get_count(c) > 0) {
        Instr *li = (Instr*)&ir_get_buffer(c)[ir_get_count(c) - 1];
        li->temp_dest = 4;
        li->temp_src1 = (uint32_t)at[0];
        li->temp_src2 = (uint32_t)at[1];
        li->imm = IR_CALL_ARG01_REG;
        li->cond = 0;
        li->width = 0;
        ir_emit_call_arg(c, (uint32_t)at[2], 0, 255);
        ir_emit_call_arg(c, (uint32_t)at[3], 0, 255);
    }
}

/* __int128 -> float/double via the zero_rt helper zc_i128_to_fp_bits, which
 * returns the correctly rounded IEEE bit pattern in an integer register (no
 * FP return convention needed); the bits are moved into the FP model through
 * a stack slot. A raw cvtsi2sd on a GPR128 only read the low 64 bits. */
int zc_emit_128_to_fp(ZeroCCCompiler *c, int src128, bool is_unsigned, bool to_f32) {
    if (zc_target_is_32bit(c)) return zc_w32_i128_to_fp(c, src128, is_unsigned, to_f32);
    int alo = zc_alloc_temp(c); ir_emit_lo128(c, alo, src128);
    int ahi = zc_alloc_temp(c); ir_emit_hi128(c, ahi, src128);
    int fl = zc_alloc_temp(c);  ir_emit_mov_imm(c, fl, (is_unsigned ? 1 : 0) | (to_f32 ? 2 : 0));
    int z = zc_alloc_temp(c);   ir_emit_mov_imm(c, z, 0);
    int at[4] = {alo, ahi, fl, z};
    zc_emit_rt_call_4int(c, "zc_i128_to_fp_bits", at);
    int bits = zc_alloc_temp(c); ir_emit_mov_reg(c, bits, VREG_0);
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t off = c->loc.stack_frame;
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -off);
    int f = zc_alloc_temp(c);
    if (to_f32) { ir_emit_store_32(c, bits, addr); ir_emit_vloadss(c, (uint32_t)f, (uint32_t)addr); }
    else        { ir_emit_store_64(c, bits, addr); ir_emit_vloadsd(c, (uint32_t)f, (uint32_t)addr); }
    c->expr.is_float = 1;
    c->expr.is_128 = 0;
    return f;
}

/* g op= int for a float/double global: load the current value, apply the
 * operator in floating point to the converted RHS, return the result temp. */
int zc_emit_global_fp_compound(ZeroCCCompiler *c, int op, bool is_f32, int gaddr, int rhs) {
    int curr = zc_alloc_temp(c);
    if (is_f32) ir_emit_vloadss(c, (uint32_t)curr, (uint32_t)gaddr);
    else ir_emit_vloadsd(c, (uint32_t)curr, (uint32_t)gaddr);
    int res = zc_alloc_temp(c);
    switch (op) {
        case TK_ADD_ASSIGN: ir_emit_fadd(c, (uint32_t)res, (uint32_t)curr, (uint32_t)rhs); break;
        case TK_SUB_ASSIGN: ir_emit_fsub(c, (uint32_t)res, (uint32_t)curr, (uint32_t)rhs); break;
        case TK_MUL_ASSIGN: ir_emit_fmul(c, (uint32_t)res, (uint32_t)curr, (uint32_t)rhs); break;
        case TK_DIV_ASSIGN: ir_emit_fdiv(c, (uint32_t)res, (uint32_t)curr, (uint32_t)rhs); break;
        default:            ir_emit_fmov(c, (uint32_t)res, (uint32_t)rhs); break;
    }
    if (is_f32) { /* a float result is rounded before it is used again */
        int ss = zc_alloc_temp(c);
        ir_emit_cvtsd2ss(c, (uint32_t)ss, (uint32_t)res);
        res = zc_alloc_temp(c);
        ir_emit_cvtss2sd(c, (uint32_t)res, (uint32_t)ss);
    }
    return res;
}

/* Value returned from an inlined function, normalized to the return type's
 * representation: an integer value from a float/double function converts to
 * FP (u64/int128 aware), and a float/double value from an integer function
 * converts to integer. Each direction used to be FMOVed raw into a result
 * temp of the other class - the FP->int direction left the integer result
 * temp unwritten (execute/cvt-1: an inlined
 * `long g1(double x) { return (double)(long)x; }` returned garbage). */
int zc_inline_ret_to_fp(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef expr, int res) {
    const ZeroCCType *t = &c->lowering.inlining.return_type;
    bool fp = (t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE) && !t->is_half && !t->is_bf16 &&
              !zc_zt_is_quad(c, t) && !(t->is_decimal && zc_dec_active(c));
    if (fp && res != TEMP_NONE && !c->expr.is_float)
        return zc_emit_int_to_double_node(c, arena, expr, res, t->tag == TYPE_FLOAT);
    if (!fp && res != TEMP_NONE && c->expr.is_float &&
        (t->tag == TYPE_BOOL || t->tag == TYPE_INT8 || t->tag == TYPE_UINT8 ||
         t->tag == TYPE_INT16 || t->tag == TYPE_UINT16 || t->tag == TYPE_INT32 ||
         t->tag == TYPE_UINT32 || t->tag == TYPE_ENUM || t->tag == TYPE_INT64 ||
         t->tag == TYPE_UINT64)) {
        /* float -> _Bool is value != 0.0, not a truncating conversion. */
        if (t->tag == TYPE_BOOL) {
            int it = lower_bool_from_double(c, res);
            c->expr.is_float = 0;
            return it;
        }
        int it = zc_alloc_temp(c);
        ir_emit_cvttsd2si(c, (uint32_t)it, (uint32_t)res);
        c->expr.is_float = 0;
        return it;
    }
    return res;
}

static bool zc_ti_vm_array(const TypeInfo *t) {
    for (; t && t->kind == TYPE_KIND_ARRAY; t = t->details.array.base)
        if (t->details.array.is_vla) return true;
    return false;
}

/* A pointer (or decaying array) whose element is itself a VLA row. */
static bool zc_ti_vm_elem(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    if (ref == AST_NULL) return false;
    const TypeInfo *t = ast_node_get_typeinfo(c, zero_cc_ast_get(arena, ref));
    if (!t) return false;
    if (t->kind == TYPE_KIND_POINTER) return zc_ti_vm_array(t->details.pointer.base);
    return t->kind == TYPE_KIND_ARRAY && zc_ti_vm_array(t->details.array.base);
}

/* The pointer operand of `+`/`-` whose element is a VLA row, or AST_NULL. */
static ASTRef zc_vm_operand(ZeroCCCompiler *c, ZeroCCASTArena *arena, const ZeroCCASTNode *n) {
    if (zc_ti_vm_elem(c, arena, n->left)) return n->left;
    return zc_ti_vm_elem(c, arena, n->right) ? n->right : AST_NULL;
}

/* The array type `depth` subscripts below the object `s` points at or names,
 * or NULL when that level is not an array. */
static const ZeroCCType *zc_vm_level(const ZeroCCSym *s, int depth) {
    const ZeroCCType *t = s->type.base;
    for (int i = 1; i < depth && t; i++) t = t->base;
    return t && t->tag == TYPE_ARRAY ? t : NULL;
}

/* True when every runtime dimension from `depth` down has a saved value. */
static bool zc_vm_dims_saved(const ZeroCCSym *s, int depth) {
    int i = depth - 1;
    for (const ZeroCCType *t = zc_vm_level(s, depth); t && t->tag == TYPE_ARRAY; t = t->base, i++) {
        if (t->is_vla && (i >= ZC_VM_LEVELS || s->vm_dim_off[i] <= 0)) return false;
    }
    return true;
}

/* The variable that carries the row stride of the pointer expression `base`,
 * the named array or row pointer it was derived from, and how many subscripts
 * down the element of `base` sits. */
ZeroCCSym *zc_vm_row_sym(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef base, int *depth) {
    ZeroCCASTNode *n = base == AST_NULL ? NULL : zero_cc_ast_get(arena, base);
    if (!n) return NULL;
    if (n->tag != NODE_IDENT) {
        if (!zc_ti_vm_elem(c, arena, base)) return NULL;
        if (n->tag == NODE_BINOP && (n->aux.op == TK_PLUS || n->aux.op == TK_MINUS))
            return zc_vm_row_sym(c, arena, zc_vm_operand(c, arena, n), depth);
        if (n->tag == NODE_ASSIGN ||
            (n->tag == NODE_UNOP && (n->aux.op == TK_INC || n->aux.op == TK_DEC)))
            return zc_vm_row_sym(c, arena, n->left, depth);
        if (n->tag == NODE_UNOP && n->aux.op == TK_AMP) {
            ZeroCCASTNode *e = zero_cc_ast_get(arena, n->left);
            if (e && e->tag == NODE_INDEX && zc_ti_vm_elem(c, arena, e->left))
                return zc_vm_row_sym(c, arena, e->left, depth);
            return NULL;
        }
        /* `a[i]` and `*p` are rows that decay one level further down. */
        ASTRef from = AST_NULL;
        if (n->tag == NODE_INDEX) {
            from = zc_ti_vm_elem(c, arena, n->left) ? n->left : n->right;
        } else if (n->tag == NODE_UNOP && n->aux.op == TK_STAR) {
            from = n->left;
        }
        ZeroCCSym *s = zc_vm_row_sym(c, arena, from, depth);
        if (!s || !zc_vm_level(s, *depth + 1) || !zc_vm_dims_saved(s, *depth + 1)) return NULL;
        ++*depth;
        return s;
    }
    ZeroCCSym *s = zero_cc_find_local(c, n->s.str);
    if (!s || !s->type.base || s->type.base->tag != TYPE_ARRAY ||
        !zc_type_chain_has_vla(*s->type.base) || !zc_vm_dims_saved(s, 1)) return NULL;
    *depth = 1;
    return s;
}

/* Save one runtime dimension of the element type of local symbol `index`. */
void zc_vm_save_dim(ZeroCCCompiler *c, size_t index, int level, int value) {
    if (level >= ZC_VM_LEVELS) return;
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    c->loc.syms[index].vm_dim_off[level] = (int32_t)c->loc.stack_frame;
    ir_emit_store(c, value, BE(c)->fp_reg, -c->loc.syms[index].vm_dim_off[level]);
}

/* C11 6.7.6.2p5: the bounds of a local `T (*p)[n][m]` are evaluated where `p`
 * is declared.  Keep them in hidden slots, the way a parameter does. */
void zc_capture_row_bound(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCSym *s) {
    if (s->is_param || s->is_static_local || s->type.tag != TYPE_PTR) return;
    size_t index = (size_t)(s - c->loc.syms);
    int level = 0;
    for (const ZeroCCType *t = s->type.base; t && t->tag == TYPE_ARRAY; t = t->base, level++) {
        if (!t->is_vla || !t->vla_dim) continue;
        zc_vm_save_dim(c, index, level, lower_expr(c, arena, (ASTRef)t->vla_dim));
    }
}

/* `p++` / `--p` on a named row pointer steps by the runtime row size;
 * TEMP_NONE when `node` is something else. */
int zc_vm_row_incdec(ZeroCCCompiler *c, ZeroCCASTArena *arena, const ZeroCCASTNode *node) {
    const ZeroCCASTNode *v = zero_cc_ast_get(arena, node->left);
    if (!v || v->tag != NODE_IDENT) return TEMP_NONE;
    int depth = 0;
    ZeroCCSym *row = zc_vm_row_sym(c, arena, node->left, &depth);
    if (!row || row != zero_cc_find_local(c, v->s.str) || row->type.tag != TYPE_PTR) return TEMP_NONE;
    int old_v = zc_alloc_temp(c);
    zc_sym_load(c, row, 0, old_v);
    int step = zc_emit_vm_row_stride(c, row, depth);
    int new_v = zc_alloc_temp(c);
    if (node->aux.op == TK_INC) ir_emit_add(c, new_v, old_v, step);
    else ir_emit_sub(c, new_v, old_v, step);
    zc_sym_store(c, row, 0, new_v);
    c->expr.is_float = 0;
    return (node->flags & 1) ? old_v : new_v;
}

/* Bytes in one row `depth` subscripts down: the constant dimensions and the
 * leaf size, times each saved runtime dimension. */
int zc_emit_vm_row_stride(ZeroCCCompiler *c, const ZeroCCSym *s, int depth) {
    size_t fixed = 1;
    const ZeroCCType *t = zc_vm_level(s, depth);
    for (const ZeroCCType *it = t; it && it->tag == TYPE_ARRAY; it = it->base) {
        if (!it->is_vla) fixed *= it->array_len;
        t = it->base;
    }
    fixed *= t && t->size > 0 ? t->size : 1;
    int stride = zc_alloc_temp(c);
    ir_emit_mov_imm(c, stride, (int32_t)fixed);
    int i = depth - 1;
    for (const ZeroCCType *it = zc_vm_level(s, depth); it && it->tag == TYPE_ARRAY; it = it->base, i++) {
        if (!it->is_vla) continue;
        int dim = zc_alloc_temp(c);
        ir_emit_load(c, dim, BE(c)->fp_reg, -s->vm_dim_off[i]);
        int product = zc_alloc_temp(c);
        ir_emit_mul(c, product, stride, dim);
        stride = product;
    }
    return stride;
}

bool zc_reject_vm_stride(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
    bool bad = false;
    switch (node->tag) {
    case NODE_INDEX: {
        const TypeInfo *t = ast_node_get_typeinfo(c, node);
        int depth = 0;
        bad = zc_ti_vm_array(t) && !zc_vm_row_sym(c, arena, node->left, &depth);
        break;
    }
    case NODE_BINOP: {
        if (node->aux.op != TK_PLUS && node->aux.op != TK_MINUS) break;
        ASTRef p = zc_vm_operand(c, arena, node);
        int depth = 0;
        bad = p != AST_NULL && !zc_vm_row_sym(c, arena, p, &depth);
        break;
    }
    case NODE_UNOP: {
        if ((node->aux.op != TK_INC && node->aux.op != TK_DEC) ||
            !zc_ti_vm_elem(c, arena, node->left)) break;
        /* Only a named row pointer steps in place. */
        const ZeroCCASTNode *v = zero_cc_ast_get(arena, node->left);
        int depth = 0;
        bad = !v || v->tag != NODE_IDENT || !zc_vm_row_sym(c, arena, node->left, &depth);
        break;
    }
    case NODE_ASSIGN: {
        int depth = 0;
        bad = node->aux.op != TK_ASSIGN && zc_ti_vm_elem(c, arena, node->left) &&
              !zc_vm_row_sym(c, arena, node->left, &depth);
        break;
    }
    default:
        break;
    }
    if (!bad) return false;
    diag_report_error_at_token(c, "pointer arithmetic on a variable-length array row is not supported yet; "
                                  "index the named array directly");
    c->diag.had_error = 1;
    return true;
}

int zc_lower_record_copy(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, size_t size) {
    int value = lower_expr(c, arena, ref);
    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + (int32_t)((size + 15) & ~(size_t)15);
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
    zero_cc_emit_struct_copy_to_addr(c, arena, addr, size, ref, value);
    c->expr.is_float = 0;
    return addr;
}
