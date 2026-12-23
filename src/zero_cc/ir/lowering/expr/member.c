/* AST Lowering - expression cases split out of lower_expr_body (Sprint 381) */

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/expr_internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"

/* Narrow the memory access, not just the result. A final scalar member
 * may have no readable bytes beyond its declared object width. Bit-fields
 * still use their own allocation-unit path; register extension stays in
 * the common member tail. */
static void emit_member_scalar(ZeroCCCompiler *c, int dst, int addr, size_t width) {
    switch (width) {
        case 1: ir_emit_load_byte(c, dst, addr); break;
        case 2: ir_emit_load_16(c, dst, addr); break;
        case 4: ir_emit_load_32(c, dst, addr); break;
        default: ir_emit_deref(c, dst, addr); break;
    }
}

static void emit_member_frame_scalar(ZeroCCCompiler *c, int dst, int32_t offset, size_t width) {
    if (!width) {
        ir_emit_load(c, dst, BE(c)->fp_reg, offset);
        return;
    }
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, offset);
    emit_member_scalar(c, dst, addr, width);
}

int zc_lower_expr_member(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    (void)ref;
    (void)arena;
    (void)node;
        TypeInfo *member_ti = ast_node_get_typeinfo(c, node);
        /* An array result decays to its address. Its first bytes are
         * element data, not a scalar value for the aggregate fold. */
        if (c->lto_mode && c->lto_ctx &&
            !(member_ti && member_ti->kind == TYPE_KIND_ARRAY)) {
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
        /* Load member value from memory (Rvalue context) */
        int32_t member_offset = 0;
        int chain_depth = 0;
        ZeroCCASTNode *curr = node;
        ZeroCCASTNode *innermost = node;
        ASTRef base_ref = ref;
        while (curr && curr->tag == NODE_MEMBER) {
            member_offset += (int32_t)curr->aux.alt;
            chain_depth++;
            innermost = curr;
            base_ref = curr->left;
            curr = zero_cc_ast_get(arena, curr->left);
        }
        ZeroCCASTNode *base_node = curr;
        /* The member node directly above the base decides whether the
         * base is a pointer (->) or a struct object (.). */
        bool base_is_ptr = (innermost && (innermost->flags & NODE_MEMBER_IS_ARROW)) != 0;
        if (base_is_ptr && zc_is_array_base(c, arena, innermost, base_node)) base_is_ptr = false;
        /* C99 6.7.2.3: a complex member is an address-form value, just
         * like a complex local - consumers (__real__/__imag__, complex
         * arithmetic and assignment) load the two halves from the
         * address.  Loading it as a scalar here would read the real
         * part as the "value" and drop the imaginary half. */
        if (member_ti && member_ti->kind == TYPE_KIND_COMPLEX) {
            int cx_addr = zero_cc_lower_lvalue_addr(c, arena, ref);
            if (cx_addr != TEMP_NONE) {
                /* Sprint 579: _Atomic _Complex member read snapshots
                 * the whole object atomically. */
                const TypeInfo *mel = member_ti->details.array.base;
                if ((member_ti->modifiers & TYPE_MOD_ATOMIC) && mel &&
                    zc_atomic_cx_wide(c, type_size(mel)))
                    cx_addr = zc_atomic_cx_snapshot(c, cx_addr, type_size(mel));
                c->expr.is_float = 0;
                return cx_addr;
            }
        }
        /* Sprint 537: a GNU vector member is an address-form value,
         * like a vector local (which decays to its address) and the
         * complex member above. Every consumer assumes it:
         * ast_expr_is_vector_addr is true for any vector-typed node,
         * subscripting adds the lane offset to the base, vector
         * assignment copies from the base address. The scalar load
         * chains below returned the vector's first word as a
         * "pointer", so s.v[0], x = s.v and s.v += ... dereferenced
         * lane data and segfaulted (the assignment s.v = ... itself
         * was fine). */
        if (member_ti && type_is_vector(member_ti)) {
            int vec_addr = zero_cc_lower_lvalue_addr(c, arena, ref);
            if (vec_addr != TEMP_NONE) {
                c->expr.is_float = 0;
                return vec_addr;
            }
        }
        /* A __float128 member (quad model) is an address-form value,
         * like a complex member. */
        if (member_ti && zc_ti_is_quad(c, member_ti)) {
            int q_addr = zero_cc_lower_lvalue_addr(c, arena, ref);
            if (q_addr != TEMP_NONE) {
                c->expr.is_float = 0;
                return q_addr;
            }
        }
        if (member_ti && member_ti->is_decimal && member_ti->dec_width == 128 && zc_dec_active(c)) {
            /* A _Decimal128 member is an address-form value too. */
            int d_addr = zero_cc_lower_lvalue_addr(c, arena, ref);
            if (d_addr != TEMP_NONE) {
                c->expr.is_float = 0;
                return d_addr;
            }
        }
        if (member_ti && member_ti->is_decimal && member_ti->dec_width == 32 && zc_dec_active(c)) {
            /* A _Decimal32 member: the raw BID pattern in an
             * integer temp (the float member paths below would
             * widen it as a binary float). The address goes
             * through the SROA-aware lvalue path. */
            int d_addr = zero_cc_lower_lvalue_addr_sroa(c, arena, ref);
            if (d_addr != TEMP_NONE) {
                int v32 = zc_alloc_temp(c);
                ir_emit_load_32(c, (uint32_t)v32, (uint32_t)d_addr);
                c->expr.is_float = 0;
                return v32;
            }
        }
        bool member_is_array = (member_ti && member_ti->kind == TYPE_KIND_ARRAY);
        bool member_is_struct = (member_ti && (member_ti->kind == TYPE_KIND_STRUCT || member_ti->kind == TYPE_KIND_UNION));
        bool member_is_float = (member_ti && type_is_floating(member_ti) && !member_is_array);
        size_t member_sz = member_ti ? type_size(member_ti) : 0;
        /* GNU multi-word bit-field (Sprint 113): a 16-byte allocation
         * unit where the field does not fit in the low word
         * (bit_offset + bit_width > 64). The load subpaths below take
         * the whole unit into a GPR128 (lo,hi) temp and the shared
         * bit-field tail extracts it in the 128-bit domain. */
        bool member_is_wide_bf = (node->flags & NODE_MEMBER_IS_BITFIELD) &&
            ((int)(node->aux.step & 0xFF) + (int)((node->aux.step >> 8) & 0xFF)) > 64;
        /* Sprint 450: a bit-field reaching above bit 32 needs the whole
         * 64-bit container loaded even when its promoted type is int
         * (a narrow field in the upper half of a wide container); a
         * pointer-sized deref on 32-bit targets read only the low
         * word and the field came back zero. */
        bool member_bf64 = (node->flags & NODE_MEMBER_IS_BITFIELD) &&
            ((int)(node->aux.step & 0xFF) + (int)((node->aux.step >> 8) & 0xFF)) > 32;
        /* Sprint 1002: ILP32 declared __int128 field wider than 32
         * bits reads byte-wise into an address-form slot. */
        if (zc_target_is_32bit(c) && (node->flags & NODE_MEMBER_IS_BITFIELD) &&
            (int)((node->aux.step >> 8) & 0xFF) > 32 &&
            ((int)((node->aux.step >> 8) & 0xFF) > 64 ||
             (member_ti && member_ti->kind == TYPE_KIND_INT128)) &&
            ((node->aux.step >> 17) & 1) == 0) {
            int bf_addr = zero_cc_lower_lvalue_addr(c, arena, ref);
            if (bf_addr != TEMP_NONE) {
                return zc_bf_w32_i128_load(c, bf_addr,
                    (int)(node->aux.step & 0xFF),
                    (int)((node->aux.step >> 8) & 0xFF),
                    ((node->aux.step >> 16) & 1) != 0);
            }
        }
        /* Sprint 450: a field of at most 64 bits crossing the 64-bit
         * boundary (packed straddle) reads byte-wise from its
         * container address - the load128 path has no 32-bit emitter
         * and touches bytes outside the object. */
        if (member_is_wide_bf &&
            (int)((node->aux.step >> 8) & 0xFF) <= 64 &&
            ((node->aux.step >> 17) & 1) == 0) {
            int bf_addr = zero_cc_lower_lvalue_addr(c, arena, ref);
            if (bf_addr != TEMP_NONE) {
                int boff = (int)(node->aux.step & 0xFF);
                int bw = (int)((node->aux.step >> 8) & 0xFF);
                bool bf_signed = ((node->aux.step >> 16) & 1) != 0;
                bool bf_wide = zc_target_is_32bit(c);
                int val = zc_bf_load_bytes(c, bf_addr, boff, bw, bf_wide);
                if (bf_signed && bw > 0 && bw < 64) {
                    int64_t sign_bit = (int64_t)(1ULL << (bw - 1));
                    int s_temp = zc_alloc_temp(c);
                    if (bf_wide) ir_emit_mov64_imm(c, s_temp, sign_bit);
                    else ir_emit_mov_imm(c, s_temp, sign_bit);
                    int x_temp = zc_alloc_temp(c);
                    if (bf_wide) ir_emit_xor64(c, x_temp, val, s_temp);
                    else ir_emit_xor(c, x_temp, val, s_temp);
                    int e_temp = zc_alloc_temp(c);
                    if (bf_wide) ir_emit_sub64(c, e_temp, x_temp, s_temp);
                    else ir_emit_sub(c, e_temp, x_temp, s_temp);
                    val = e_temp;
                }
                c->expr.is_float = 0;
                c->expr.is_128 = 0;
                if (member_ti && member_ti->kind == TYPE_KIND_INT128)
                    return zc_bf_value_to_i128(c, val, bf_signed,
                                               bf_wide || !zc_target_is_32bit(c));
                if (bf_wide && bw <= 32) {
                    int t = zc_alloc_temp(c);
                    ir_emit_trunc64_32(c, t, val);
                    val = t;
                    c->expr.is_64 = 0;
                } else {
                    c->expr.is_64 = bf_wide ? 1 : 0;
                }
                return val;
            }
        }
        /* A __int128 member loads as a GPR128 pair (16 bytes);
         * the plain 8-byte deref in the load chains below would
         * silently drop the high half. */
        bool member_is_128 = (member_ti && member_ti->kind == TYPE_KIND_INT128);
        /* Fallback: derive member float-ness from the base struct's layout.
         * Only when the typeinfo (aux.extra) is unavailable AND for a
         * single (un-chained) member access - when typeinfo exists it is
         * authoritative (e.g. a `ull` union member must not be treated
         * as float just because a double member shares its offset).
         * NOTE: do NOT read innermost->s.str here - for NODE_MEMBER the
         * name (s.str) shares a union with aux.alt (offset), and semantic
         * analysis overwrites it.  member_name (set by the semantic pass)
         * is used first: union members ALL share offsets, so offset-only
         * matching would pick whichever member is recorded first (a
         * miscompile for `u.ll` on `union { double d; ull ll; }`). */
        if (!member_ti && !member_is_array && innermost &&
            base_node && base_node->tag == NODE_IDENT) {
            ZeroCCType *st = NULL;
            ZeroCCSym *bs = zero_cc_find_local(c, base_node->s.str);
            if (bs && !bs->is_extern) {
                st = (base_is_ptr && bs->type.tag == TYPE_PTR) ? bs->type.base : &bs->type;
            } else {
                ZeroCCGlobalVar *bg = find_global_var(c, base_node->s.str);
                if (bg) {
                    st = (bg->type.tag == TYPE_PTR) ? bg->type.base : &bg->type;
                }
            }
            if (st && (st->tag == TYPE_STRUCT || st->tag == TYPE_UNION) && st->member_count <= 64) {
                size_t in_off = (size_t)innermost->aux.alt;
                const char *mname = innermost->member_name;
                size_t match = st->member_count; /* none */
                for (size_t m = 0; m < st->member_count; m++) {
                    if (mname && strcmp(mname, st->members[m].name) == 0) {
                        match = m;
                        break;
                    }
                }
                if (match == st->member_count) {
                    for (size_t m = 0; m < st->member_count; m++) {
                        if (st->members[m].offset == in_off) {
                            match = m;
                            break;
                        }
                    }
                }
                if (match < st->member_count &&
                    (st->members[match].tag == TYPE_FLOAT || st->members[match].tag == TYPE_DOUBLE)) {
                    member_is_float = true;
                    member_sz = st->members[match].size ? st->members[match].size :
                        (st->members[match].tag == TYPE_FLOAT ? 4 : 8);
                }
            }
        }
        size_t scalar_width = 0;
        if (!(node->flags & NODE_MEMBER_IS_BITFIELD) && type_is_integer(member_ti) &&
            (member_sz == 1 || member_sz == 2 || member_sz == 4)) {
            scalar_width = member_sz;
        }
        int32_t base_stack_offset = 0;
        int val_temp = zc_alloc_temp(c);
        /* Multi-segment chains (o.p->v, a.b.c, p->a->b): the flat
         * offset-summing paths below cannot dereference intermediate
         * pointer members, so compute the address generically (C5). */
        int multi_addr = TEMP_NONE;
        if (chain_depth >= 2) {
            multi_addr = lower_member_chain_addr(c, arena, node);
            if (multi_addr != TEMP_NONE) {
                if (member_is_array || member_is_struct) {
                    ir_emit_mov_reg(c, val_temp, multi_addr);
                    c->expr.is_float = 0;
                    return val_temp;
                }
                if (member_is_float) {
                    if (member_sz == 4) ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)multi_addr);
                    else ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)multi_addr);
                    c->expr.is_float = 1;
                    return val_temp;
                }
                if (member_is_128) { if (zc_target_is_32bit(c)) ir_emit_mov_reg(c, val_temp, multi_addr); else ir_emit_load128(c, val_temp, multi_addr); c->expr.is_128 = 1; }
                else if (member_is_wide_bf) {
                    ir_emit_load128(c, val_temp, multi_addr);
                } else if (zc_target_is_32bit(c) && (member_sz == 8 || member_bf64)) {
                    ir_emit_load64(c, val_temp, multi_addr, 0);
                    c->expr.is_64 = 1;
                } else {
                    emit_member_scalar(c, val_temp, multi_addr, scalar_width);
                }
            }
        }
        if (multi_addr == TEMP_NONE && base_node && base_node->tag == NODE_IDENT) {
            ZeroCCSym *sym = zero_cc_find_local(c, base_node->s.str);
            ZeroCCGlobalVar *ggv = (sym && !sym->is_extern) ? NULL : find_global_var(c, base_node->s.str);
            if (ggv) {
                    /* Global struct/union base: load the variable address,
                     * add the member offset, then load/deref. */
                    int gaddr = zc_alloc_temp(c);
                    ir_emit_global_addr(c, gaddr, ggv);
                    if (base_is_ptr) {
                        int ptr_temp = zc_alloc_temp(c);
                        ir_emit_deref(c, ptr_temp, gaddr);
                        gaddr = ptr_temp;
                    }
                    int gaddr2 = gaddr;
                    if (member_offset != 0) {
                        int goff = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, goff, member_offset);
                        gaddr2 = zc_alloc_temp(c);
                        ir_emit_add(c, gaddr2, gaddr, goff);
                    }
                    if (member_is_float) {
                        if (member_sz == 4) ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)gaddr2);
                        else ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)gaddr2);
                        c->expr.is_float = 1;
                        return val_temp;
                    }
                    if (member_is_array || member_is_struct) {
                        ir_emit_mov_reg(c, val_temp, gaddr2);
                        c->expr.is_float = 0;
                        return val_temp;
                    }
                    if (member_is_128) { if (zc_target_is_32bit(c)) ir_emit_mov_reg(c, val_temp, gaddr2); else ir_emit_load128(c, val_temp, gaddr2); c->expr.is_128 = 1; }
                    else if (member_is_wide_bf) ir_emit_load128(c, val_temp, gaddr2);
                    else if (zc_target_is_32bit(c) && (member_sz == 8 || member_bf64)) {
                        ir_emit_load64(c, val_temp, gaddr2, 0);
                        c->expr.is_64 = 1;
                    } else emit_member_scalar(c, val_temp, gaddr2, scalar_width);
            } else if (sym && base_is_ptr) {
                /* Unknown identifier falls through to the local-style
                 * load below with base_stack_offset 0. */
                /* p->member: base is a pointer. Load the pointer value,
                 * add the member offset, and dereference. (The trailing
                 * size-narrowing below handles sub-8-byte members.) */
                int ptr_temp = zc_alloc_temp(c);
                ir_emit_load(c, ptr_temp, BE(c)->fp_reg, -sym->stack_offset);
                int addr_temp = ptr_temp;
                if (member_offset != 0) {
                    int off_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, off_temp, member_offset);
                    addr_temp = zc_alloc_temp(c);
                    ir_emit_add(c, addr_temp, ptr_temp, off_temp);
                }
                if (member_is_array || member_is_struct) {
                    ir_emit_mov_reg(c, val_temp, addr_temp);
                    c->expr.is_float = 0;
                    return val_temp;
                } else if (member_is_float) {
                    if (member_sz == 4) ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                    else ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                    c->expr.is_float = 1;
                    return val_temp;
                } else {
                    if (member_is_128) { if (zc_target_is_32bit(c)) ir_emit_mov_reg(c, val_temp, addr_temp); else ir_emit_load128(c, val_temp, addr_temp); c->expr.is_128 = 1; }
                    else if (member_is_wide_bf) ir_emit_load128(c, val_temp, addr_temp);
                    else if (zc_target_is_32bit(c) && (member_sz == 8 || member_bf64)) {
                        ir_emit_load64(c, val_temp, addr_temp, 0);
                        c->expr.is_64 = 1;
                    } else emit_member_scalar(c, val_temp, addr_temp, scalar_width);
                }
            } else if (sym && sym->is_vla_struct) {
                /* GNU VLA struct local/param: the frame slot holds the
                 * runtime-allocated object POINTER (OP_VLA_ALLOC), so
                 * member access must load the pointer and use
                 * pointer-relative addressing (LEAing the slot would
                 * clobber the saved pointer with member data). */
                int base_addr = zc_alloc_temp(c);
                ir_emit_load(c, base_addr, BE(c)->fp_reg, -sym->stack_offset);
                int addr_temp = base_addr;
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
                if (off_temp != TEMP_NONE) {
                    addr_temp = zc_alloc_temp(c);
                    ir_emit_add(c, addr_temp, base_addr, off_temp);
                } else if (member_offset != 0) {
                    int otemp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, otemp, member_offset);
                    addr_temp = zc_alloc_temp(c);
                    ir_emit_add(c, addr_temp, base_addr, otemp);
                }
                if (member_is_array || member_is_struct) {
                    ir_emit_mov_reg(c, val_temp, addr_temp);
                    c->expr.is_float = 0;
                    return val_temp;
                } else if (member_is_float) {
                    if (member_sz == 4) ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                    else ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                    c->expr.is_float = 1;
                    return val_temp;
                } else {
                    if (member_is_128) { if (zc_target_is_32bit(c)) ir_emit_mov_reg(c, val_temp, addr_temp); else ir_emit_load128(c, val_temp, addr_temp); c->expr.is_128 = 1; }
                    else if (member_is_wide_bf) ir_emit_load128(c, val_temp, addr_temp);
                    else if (zc_target_is_32bit(c) && (member_sz == 8 || member_bf64)) {
                        ir_emit_load64(c, val_temp, addr_temp, 0);
                        c->expr.is_64 = 1;
                    } else emit_member_scalar(c, val_temp, addr_temp, scalar_width);
                }
            } else if (sym && (sym->is_capture_mirror || zc_sym_uses_data_section(sym))) {
                /* Sprint 579: captured aggregate lives in the enclosing
                 * frame; the mirror slot holds its address. Member
                 * access goes through that pointer, not frame-relative
                 * (which read the pointer slot's own bytes). */
                int addr_temp = zc_sym_addr(c, sym, member_offset);
                if (member_is_array || member_is_struct) {
                    ir_emit_mov_reg(c, val_temp, addr_temp);
                    c->expr.is_float = 0;
                    return val_temp;
                } else if (member_is_float) {
                    if (member_sz == 4) ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                    else ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                    c->expr.is_float = 1;
                    return val_temp;
                } else {
                    if (member_is_128) { if (zc_target_is_32bit(c)) ir_emit_mov_reg(c, val_temp, addr_temp); else ir_emit_load128(c, val_temp, addr_temp); c->expr.is_128 = 1; }
                    else if (member_is_wide_bf) ir_emit_load128(c, val_temp, addr_temp);
                    else if (zc_target_is_32bit(c) && (member_sz == 8 || member_bf64)) {
                        ir_emit_load64(c, val_temp, addr_temp, 0);
                        c->expr.is_64 = 1;
                    } else emit_member_scalar(c, val_temp, addr_temp, scalar_width);
                }
            } else if (sym) {
                if (sym->is_sroa) {
                    int m_idx = -1;
                    if (innermost && innermost->member_name) {
                        for (size_t m = 0; m < sym->type.member_count; m++) {
                            if (strcmp(innermost->member_name, sym->type.members[m].name) == 0) {
                                m_idx = (int)m;
                                break;
                            }
                        }
                    }
                    if (m_idx < 0) {
                        for (size_t m = 0; m < sym->type.member_count; m++) {
                            if (sym->type.members[m].offset == (size_t)member_offset) {
                                m_idx = (int)m;
                                break;
                            }
                        }
                    }
                    if (m_idx >= 0 && m_idx < 16) {
                        int32_t slot_off = -sym->sroa_offsets[m_idx];
                        if (member_is_float) {
                            ir_emit_fload(c, (uint32_t)val_temp, TEMP_NONE, slot_off);
                            c->expr.is_float = 1;
                            return val_temp;
                        }
                        ir_emit_load(c, val_temp, BE(c)->fp_reg, slot_off);
                        if (member_ti) lower_extend_narrow(c, val_temp, member_ti);
                        c->expr.is_float = 0;
                        return val_temp;
                    }
                }
                /* Local struct/union base accessed via `.`: frame-
                 * relative member load (base_stack_offset from the
                 * local's slot). */
                base_stack_offset = -sym->stack_offset;
                int32_t total_offset = base_stack_offset + member_offset;
                if (member_is_float) {
                    if (member_sz == 4) {
                        /* 4-byte float member: width-correct load - the
                         * 8-byte FLOAD reads past the member into the
                         * adjacent bytes of the struct. */
                        int a4 = zc_alloc_temp(c);
                        ir_emit_lea(c, a4, TEMP_NONE, total_offset);
                        ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)a4);
                    } else {
                        ir_emit_fload(c, (uint32_t)val_temp, TEMP_NONE, total_offset);
                    }
                    c->expr.is_float = 1;
                    return val_temp;
                }
                if (member_is_array || member_is_struct) {
                    ir_emit_lea(c, val_temp, BE(c)->fp_reg, total_offset);
                    c->expr.is_float = 0;
                    return val_temp;
                } else if (member_is_128) {
                    int waddr = zc_alloc_temp(c);
                    ir_emit_lea(c, waddr, TEMP_NONE, total_offset);
                    if (zc_target_is_32bit(c)) ir_emit_mov_reg(c, val_temp, waddr);
                    else ir_emit_load128(c, val_temp, waddr);
                    c->expr.is_128 = 1;
                } else if (member_is_wide_bf) {
                    int waddr = zc_alloc_temp(c);
                    ir_emit_lea(c, waddr, TEMP_NONE, total_offset);
                    ir_emit_load128(c, val_temp, waddr);
                } else if (zc_target_is_32bit(c) && (member_sz == 8 || member_bf64)) {
                    int waddr = zc_alloc_temp(c);
                    ir_emit_lea(c, waddr, BE(c)->fp_reg, total_offset);
                    ir_emit_load64(c, val_temp, waddr, 0);
                    c->expr.is_64 = 1;
                } else {
                    emit_member_frame_scalar(c, val_temp, total_offset, scalar_width);
                }
            } else {
                /* Base is a plain identifier that is neither a local
                 * nor a global - most importantly an INLINED function
                 * parameter (resolved by the inliner's parameter
                 * substitution when lowered as an expression; the
                 * param temp holds the argument's pointer value).
                 * Lower the base to its address/pointer value, add the
                 * member offset, and load through it. (The old code
                 * here assumed a frame-local struct and emitted a
                 * frame-relative load at the member offset - reading
                 * an unrelated slot; c-torture execute/20071120-1
                 * segfaulted at -O2 when `vec_->num` in an inlined
                 * function read [fp+0] instead of [vec_+0].) */
                int base_addr = lower_expr(c, arena, base_ref);
                int addr_temp = base_addr;
                if (member_offset != 0) {
                    int off_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, off_temp, member_offset);
                    addr_temp = zc_alloc_temp(c);
                    ir_emit_add(c, addr_temp, base_addr, off_temp);
                }
                if (member_is_array || member_is_struct) {
                    ir_emit_mov_reg(c, val_temp, addr_temp);
                    c->expr.is_float = 0;
                    return val_temp;
                } else if (member_is_float) {
                    if (member_sz == 4) ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                    else ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                    c->expr.is_float = 1;
                    return val_temp;
                } else {
                    if (member_is_128) { if (zc_target_is_32bit(c)) ir_emit_mov_reg(c, val_temp, addr_temp); else ir_emit_load128(c, val_temp, addr_temp); c->expr.is_128 = 1; }
                    else if (member_is_wide_bf) ir_emit_load128(c, val_temp, addr_temp);
                    else if (zc_target_is_32bit(c) && (member_sz == 8 || member_bf64)) {
                        ir_emit_load64(c, val_temp, addr_temp, 0);
                        c->expr.is_64 = 1;
                    } else emit_member_scalar(c, val_temp, addr_temp, scalar_width);
                }
            }
        } else if (multi_addr == TEMP_NONE && base_node && base_node->tag == NODE_COMPOUND_LIT) {
            (void)lower_expr(c, arena, base_ref);
            ZeroCCSym *sym = lowering_local_sym(c, base_node, base_node->s.str); /* index-based: name lookup misses post-bound __clit syms */
            if (sym) {
                base_stack_offset = -sym->stack_offset;
            }
            int32_t total_offset = base_stack_offset + member_offset;
            if (member_is_float) {
                if (member_sz == 4) {
                    int a4 = zc_alloc_temp(c);
                    ir_emit_lea(c, a4, TEMP_NONE, total_offset);
                    ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)a4);
                } else {
                    ir_emit_fload(c, (uint32_t)val_temp, TEMP_NONE, total_offset);
                }
                c->expr.is_float = 1;
                return val_temp;
            }
            if (member_is_array || member_is_struct) {
                ir_emit_lea(c, val_temp, BE(c)->fp_reg, total_offset);
                c->expr.is_float = 0;
                return val_temp;
            } else if (member_is_128) {
                int waddr = zc_alloc_temp(c);
                ir_emit_lea(c, waddr, TEMP_NONE, total_offset);
                if (zc_target_is_32bit(c)) ir_emit_mov_reg(c, val_temp, waddr);
                else ir_emit_load128(c, val_temp, waddr);
                c->expr.is_128 = 1;
            } else if (member_is_wide_bf) {
                int waddr = zc_alloc_temp(c);
                ir_emit_lea(c, waddr, TEMP_NONE, total_offset);
                ir_emit_load128(c, val_temp, waddr);
            } else if (zc_target_is_32bit(c) && (member_sz == 8 || member_bf64)) {
                int waddr = zc_alloc_temp(c);
                ir_emit_lea(c, waddr, BE(c)->fp_reg, total_offset);
                ir_emit_load64(c, val_temp, waddr, 0);
                c->expr.is_64 = 1;
            } else {
                emit_member_frame_scalar(c, val_temp, total_offset, scalar_width);
            }
        } else if (multi_addr == TEMP_NONE) {
            /* General expression returning struct (e.g. NODE_CALL returning buffer pointer) */
            int base_ptr = TEMP_NONE;
            if (!base_is_ptr) {
                base_ptr = zero_cc_lower_lvalue_addr(c, arena, base_ref);
            }
            if (base_ptr == TEMP_NONE) {
                base_ptr = lower_expr(c, arena, base_ref);
                if (!base_is_ptr && !ast_expr_is_struct_addr(c, arena, base_ref)) {
                    base_ptr = zc_spill_aggregate_ret_pair(c, base_ptr);
                }
            }
            int addr_temp = base_ptr;
            if (member_offset != 0) {
                /* Spill base_ptr to stack to avoid clobbering in addition */
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += 8;
                int32_t bptr_off = c->loc.stack_frame;
                ir_emit_store(c, base_ptr, BE(c)->fp_reg, -bptr_off);
                int b_temp = zc_alloc_temp(c);
                ir_emit_load(c, b_temp, BE(c)->fp_reg, -bptr_off);
                int off_temp = zc_alloc_temp(c);
                ir_emit_mov_imm(c, off_temp, member_offset);
                addr_temp = zc_alloc_temp(c);
                ir_emit_add(c, addr_temp, b_temp, off_temp);
            }
            if (member_is_array || member_is_struct) {
                ir_emit_mov_reg(c, val_temp, addr_temp);
                c->expr.is_float = 0;
                return val_temp;
            } else if (member_is_float) {
                if (member_sz == 4) ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                else ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                c->expr.is_float = 1;
                return val_temp;
            } else {
                if (member_is_128) { if (zc_target_is_32bit(c)) ir_emit_mov_reg(c, val_temp, addr_temp); else ir_emit_load128(c, val_temp, addr_temp); c->expr.is_128 = 1; }
                else if (member_is_wide_bf) ir_emit_load128(c, val_temp, addr_temp);
                else if (zc_target_is_32bit(c) && (member_sz == 8 || member_bf64)) {
                    ir_emit_load64(c, val_temp, addr_temp, 0);
                    c->expr.is_64 = 1;
                } else emit_member_scalar(c, val_temp, addr_temp, scalar_width);
            }
        }

        if (member_is_array || member_is_struct) {
            c->expr.is_float = 0;
            return val_temp;
        }

        if (node->flags & NODE_MEMBER_IS_BITFIELD) {
            uint8_t bit_offset = (uint8_t)(node->aux.step & 0xFF);
            uint8_t bit_width = (uint8_t)((node->aux.step >> 8) & 0xFF);
            bool is_signed = ((node->aux.step >> 16) & 1) != 0;
            bool sso_be = ((node->aux.step >> 17) & 1) != 0;
            int sso_unit = (int)((node->aux.step >> 18) & 0xF);
            if (sso_unit) sso_unit = 1 << sso_unit; /* log2 code -> bytes */

            if (member_is_wide_bf) {
                /* Sprint 113: 16-byte allocation unit (GPR128 value). */
                if (sso_be) {
                    val_temp = zc_emit_unit_bswap128(c, val_temp);
                }
                if (bit_offset > 0) {
                    int s_lo = zc_alloc_temp(c);
                    ir_emit_lo128(c, s_lo, val_temp);
                    int s_hi = zc_alloc_temp(c);
                    ir_emit_hi128(c, s_hi, val_temp);
                    int dlo = zc_alloc_temp(c), dhi = zc_alloc_temp(c);
                    zc_emit_128_shift(c, dlo, dhi, s_lo, s_hi, bit_offset, TK_SHR, false);
                    val_temp = zc_alloc_temp(c);
                    ir_emit_mk128(c, val_temp, dlo, dhi);
                }
                if (bit_width > 64) {
                    /* 128-bit mask (+ sign extension): the value is the
                     * field's own (128-bit) type. */
                    uint64_t hi_m = (bit_width >= 128) ? ~0ULL : ((1ULL << (bit_width - 64)) - 1);
                    int mlo = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, mlo, (int64_t)~0ULL);
                    int mhi = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, mhi, (int64_t)hi_m);
                    int mt = zc_alloc_temp(c);
                    ir_emit_mk128(c, mt, mlo, mhi);
                    int mtd = zc_alloc_temp(c);
                    ir_emit_and128(c, mtd, val_temp, mt);
                    val_temp = mtd;
                    if (is_signed && bit_width < 128) {
                        int64_t sb = (int64_t)(1ULL << (bit_width - 65));
                        int zlo = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, zlo, 0);
                        int shi = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, shi, sb);
                        int sbt = zc_alloc_temp(c);
                        ir_emit_mk128(c, sbt, zlo, shi);
                        int xt = zc_alloc_temp(c);
                        ir_emit_xor128(c, xt, val_temp, sbt);
                        val_temp = zc_alloc_temp(c);
                        ir_emit_sub128(c, val_temp, xt, sbt);
                    }
                    c->expr.is_128 = 1;
                } else {
                    /* Narrow field in the upper word: after the shift the
                     * value sits in the low bits - extract it into the
                     * int domain (promotion per the field type). */
                    int lo = zc_alloc_temp(c);
                    ir_emit_lo128(c, lo, val_temp);
                    uint64_t mask = (bit_width >= 64) ? ~0ULL : ((1ULL << bit_width) - 1);
                    int mask_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, mask_temp, (int64_t)mask);
                    int masked_temp = zc_alloc_temp(c);
                    ir_emit_and(c, masked_temp, lo, mask_temp);
                    val_temp = masked_temp;
                    if (is_signed && bit_width > 0 && bit_width < 64) {
                        int64_t sign_bit = (int64_t)(1ULL << (bit_width - 1));
                        int sign_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, sign_temp, sign_bit);
                        int xor_temp = zc_alloc_temp(c);
                        ir_emit_xor(c, xor_temp, val_temp, sign_temp);
                        val_temp = zc_alloc_temp(c);
                        ir_emit_sub(c, val_temp, xor_temp, sign_temp);
                    }
                    c->expr.is_128 = 0;
                    if (member_is_128)
                        return zc_bf_value_to_i128(c, val_temp, is_signed, true);
                }
                c->expr.is_float = 0;
                return val_temp;
            }

            /* This field fits in the low word of its allocation unit.
             * Extract an actual scalar before using scalar operations. */
            bool narrow_i128 = member_is_128 && !zc_target_is_32bit(c);
            if (narrow_i128) {
                int lo = zc_alloc_temp(c);
                ir_emit_lo128(c, lo, val_temp);
                val_temp = lo;
            }

            /* scalar_storage_order("big-endian"): the stored unit
             * bytes are big-endian - byte-swap the loaded unit into
             * the value domain before the bit shift/mask. */
            if (sso_be) {
                val_temp = zc_emit_unit_bswap(c, val_temp, sso_unit);
            }

            /* Sprint 450: on 32-bit targets a container reaching
             * above bit 32 was loaded as a GPR64 pair, so extraction
             * must run in the *64 domain - the plain ops touch only
             * the low word and the field's top bits were lost. */
            bool bf_wide = zc_target_is_32bit(c) &&
                ((int)bit_offset + (int)bit_width > 32);
            if (bit_offset > 0) {
                int shift_temp = zc_alloc_temp(c);
                ir_emit_mov_imm(c, shift_temp, (int32_t)bit_offset);
                int shifted_temp = zc_alloc_temp(c);
                if (bf_wide) ir_emit_shr64(c, shifted_temp, val_temp, shift_temp);
                else ir_emit_shr(c, shifted_temp, val_temp, shift_temp);
                val_temp = shifted_temp;
            }

            uint64_t mask = (bit_width >= 64) ? ~0ULL : ((1ULL << bit_width) - 1);
            int mask_temp = zc_alloc_temp(c);
            if (bf_wide) ir_emit_mov64_imm(c, mask_temp, (int64_t)mask);
            else ir_emit_mov_imm(c, mask_temp, (int64_t)mask);
            int masked_temp = zc_alloc_temp(c);
            if (bf_wide) ir_emit_and64(c, masked_temp, val_temp, mask_temp);
            else ir_emit_and(c, masked_temp, val_temp, mask_temp);
            val_temp = masked_temp;

            if (is_signed && bit_width > 0 && bit_width < 64) {
                int64_t sign_bit = (int64_t)(1ULL << (bit_width - 1));
                int sign_temp = zc_alloc_temp(c);
                if (bf_wide) ir_emit_mov64_imm(c, sign_temp, sign_bit);
                else ir_emit_mov_imm(c, sign_temp, sign_bit);
                int xor_temp = zc_alloc_temp(c);
                if (bf_wide) ir_emit_xor64(c, xor_temp, val_temp, sign_temp);
                else ir_emit_xor(c, xor_temp, val_temp, sign_temp);
                int ext_temp = zc_alloc_temp(c);
                if (bf_wide) ir_emit_sub64(c, ext_temp, xor_temp, sign_temp);
                else ir_emit_sub(c, ext_temp, xor_temp, sign_temp);
                val_temp = ext_temp;
            }
            if (narrow_i128)
                return zc_bf_value_to_i128(c, val_temp, is_signed, true);
            if (bf_wide && bit_width <= 32) {
                int t = zc_alloc_temp(c);
                ir_emit_trunc64_32(c, t, val_temp);
                val_temp = t;
                c->expr.is_64 = 0;
            } else if (bf_wide) {
                c->expr.is_64 = 1;
            }
        } else {
            /* Single-instruction in-place extension (replaces the old
             * AND/xor/sub arithmetic narrowing - same semantics, no extra
             * temps): sext for signed narrow members, zext for unsigned. */
            TypeInfo *ti = ast_node_get_typeinfo(c, node);
            size_t sz = ti ? type_size(ti) : 4;
            bool is_u = ti && (ti->modifiers & TYPE_MOD_UNSIGNED);
            if (sz == 1 || sz == 2 || sz == 4) {
                if (is_u) ir_emit_zext(c, val_temp, (int)sz);
                else ir_emit_sext(c, val_temp, (int)sz);
            } else if (zc_target_is_32bit(c) && sz == 8) {
                c->expr.is_64 = 1;
            }
        }

        c->expr.is_float = 0;
        return val_temp;
}
