/* AST Lowering - expression cases split out of lower_expr_body (Sprint 381) */

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/x87_ext80_complex.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/parser/init_common.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"

/* True when the leaf at byte offset `off` of aggregate `t` is _Complex. */
static bool zc_type_offset_is_complex(const ZeroCCType *t, size_t off) {
    if (!t) return false;
    if (t->is_complex) return true;
    if (t->tag == TYPE_ARRAY && t->base) {
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_offset_is_complex(t->base, el_sz ? (off % el_sz) : 0);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (off >= m->offset && off < m->offset + m->size) {
                if (m->is_complex) return true;
                /* Typedef'd complex member: is_complex on m->base. */
                if (m->base && m->base->is_complex && m->tag != TYPE_ARRAY &&
                    m->tag != TYPE_PTR) return true;
                if (m->tag == TYPE_ARRAY && m->base)
                    return zc_type_offset_is_complex(m->base, m->base->size ? ((off - m->offset) % m->base->size) : 0);
                if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base)
                    return zc_type_offset_is_complex(m->base, off - m->offset);
                return false;
            }
        }
    }
    return false;
}

/* Element size of the _Complex leaf at byte offset `off`, or 0. */
static size_t zc_type_offset_complex_esz(const ZeroCCType *t, size_t off) {
    if (!t) return 0;
    if (t->is_complex) return t->base ? t->base->size : (t->size ? t->size / 2 : 8);
    if (t->tag == TYPE_ARRAY && t->base) {
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_offset_complex_esz(t->base, el_sz ? (off % el_sz) : 0);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (off >= m->offset && off < m->offset + m->size) {
                if (m->is_complex) return m->size ? m->size / 2 : 8;
                if (m->base && m->base->is_complex && m->tag != TYPE_ARRAY &&
                    m->tag != TYPE_PTR)
                    return m->base->base ? m->base->base->size : (m->size ? m->size / 2 : 8);
                if (m->tag == TYPE_ARRAY && m->base)
                    return zc_type_offset_complex_esz(m->base, m->base->size ? ((off - m->offset) % m->base->size) : 0);
                if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base)
                    return zc_type_offset_complex_esz(m->base, off - m->offset);
                return 0;
            }
        }
    }
    return 0;
}

/* Sprint 753: half kind (1=_Float16, 2=__bf16) of the _Complex leaf
 * at `off`, or 0. Keyword member carries is_half on the member;
 * typedef'd member on m->base / its element. */
static int zc_type_offset_complex_half(const ZeroCCType *t, size_t off) {
    if (!t) return 0;
    if (t->is_complex) return zc_cx_elem_half_zt(t->base);
    if (t->tag == TYPE_ARRAY && t->base) {
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_offset_complex_half(t->base, el_sz ? (off % el_sz) : 0);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (off >= m->offset && off < m->offset + m->size) {
                if (m->is_complex)
                    return m->is_half ? 1 : (m->is_bf16 ? 2 : 0);
                if (m->base && m->base->is_complex && m->tag != TYPE_ARRAY &&
                    m->tag != TYPE_PTR)
                    return zc_cx_elem_half_zt(m->base->base);
                if (m->tag == TYPE_ARRAY && m->base)
                    return zc_type_offset_complex_half(m->base, m->base->size ? ((off - m->offset) % m->base->size) : 0);
                if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base)
                    return zc_type_offset_complex_half(m->base, off - m->offset);
                return 0;
            }
        }
    }
    return 0;
}

/* Type tag of the scalar leaf at byte offset `off` of aggregate `t`. */
static ZeroTypeTag zc_type_offset_tag(const ZeroCCType *t, size_t off) {
    if (!t) return TYPE_VOID;
    if (t->tag == TYPE_ARRAY && t->base) {
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_offset_tag(t->base, el_sz ? (off % el_sz) : 0);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (off >= m->offset && off < m->offset + m->size) {
                if (m->tag == TYPE_ARRAY && m->base)
                    return zc_type_offset_tag(m->base, m->base->size ? ((off - m->offset) % m->base->size) : 0);
                if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base)
                    return zc_type_offset_tag(m->base, off - m->offset);
                return m->tag;
            }
        }
        return TYPE_VOID;
    }
    return t->tag;
}

static bool zc_type_offset_is_bool(const ZeroCCType *t, size_t off) {
    return zc_type_offset_tag(t, off) == TYPE_BOOL;
}

static bool zc_type_offset_is_unsigned(const ZeroCCType *t, size_t off) {
    ZeroTypeTag tag = zc_type_offset_tag(t, off);
    return tag == TYPE_UINT32 || tag == TYPE_UINT64;
}

/* True when the bit-field at byte offset `off`, bit offset `boff` of
 * aggregate `t` is _Bool (a plain offset lookup cannot tell it from a
 * sibling field sharing the container). */
static bool zc_type_bf_is_bool(const ZeroCCType *t, size_t off, uint8_t boff) {
    if (!t) return false;
    if (t->tag == TYPE_ARRAY && t->base) {
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_bf_is_bool(t->base, el_sz ? (off % el_sz) : 0, boff);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (m->is_bitfield && m->offset == off && m->bit_offset == boff)
                return m->tag == TYPE_BOOL;
            if (off >= m->offset && off < m->offset + m->size &&
                ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base))
                return zc_type_bf_is_bool(m->base, off - m->offset, boff);
            if (off >= m->offset && off < m->offset + m->size &&
                m->tag == TYPE_ARRAY && m->base)
                return zc_type_bf_is_bool(m->base, off - m->offset, boff);
        }
    }
    return false;
}

/* Convert an initializer element to _Bool (value != 0) before a
 * bit-field mask would truncate it (2/0.5/NAN -> 1). */
static size_t zc_init_record_size(const TypeInfo *ti) {
    return ti && (ti->kind == TYPE_KIND_STRUCT || ti->kind == TYPE_KIND_UNION) ? type_size(ti) : 0;
}

/* A record small enough to travel in one register: its bytes are the value. */
static bool zc_init_record_in_reg(const ZeroCCCompiler *c, size_t size) {
    return size && size <= (zc_target_is_32bit(c) ? 4u : 8u) && !c->expr.is_float;
}

static int zc_bool_init_value(ZeroCCCompiler *c, int val_temp,
                              const TypeInfo *elem_ti) {
    if (elem_ti && elem_ti->kind == TYPE_KIND_COMPLEX) {
        int v = zc_complex_to_scalar(c, val_temp, elem_ti, false, true, 1, false);
        c->expr.is_float = 0;
        c->expr.is_128 = 0;
        return v;
    }
    if (c->expr.is_float) {
        int v = lower_bool_from_double(c, val_temp);
        c->expr.is_float = 0;
        return v;
    }
    int v = val_temp;
    if (c->expr.is_128) {
        int lo = zc_alloc_temp(c); ir_emit_lo128(c, lo, val_temp);
        int hi = zc_alloc_temp(c); ir_emit_hi128(c, hi, val_temp);
        v = zc_alloc_temp(c); ir_emit_or(c, v, lo, hi);
        c->expr.is_128 = 0;
    }
    lower_bool_normalize(c, v);
    return v;
}

/* ILP32 integer brace leaves, including vector lanes, use address-form
 * values: copy four memory words rather than emitting a GPR128 store. */
static bool zc_store_w32_i128_init(ZeroCCCompiler *c, ZeroTypeTag tag,
                                  const TypeInfo *src, int value, int32_t off) {
    if (!zc_target_is_32bit(c)) return false;
    if (c->expr.is_float)
        value = zc_emit_fp_to_i128(c, value, tag == TYPE_UINT128);
    else if (!c->expr.is_128)
        value = zc_w32_i128_from_scalar(c, value, c->expr.is_64, type_is_unsigned(src));
    int dst = zc_alloc_temp(c);
    ir_emit_lea(c, dst, TEMP_NONE, off);
    zc_w32_i128_copy(c, dst, value);
    c->expr.is_float = 0;
    c->expr.is_128 = 0;
    c->expr.is_64 = 0;
    return true;
}

int zc_lower_expr_compound_lit(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, ZeroCCASTNode *node) {
    (void)ref;
    (void)arena;
    (void)node;
        ZeroCCSym *sym = lowering_local_sym(c, node, node->s.str);
        if (!sym) {
            if (node->left != AST_NULL) return lower_expr(c, arena, node->left);
            return TEMP_NONE;
        }
        if (sym->is_static_local) {
            ZeroCCGlobalVar *gv = find_global_var(c, sym->static_global_name);
            int addr_temp = zc_alloc_temp(c);
            ir_emit_global_addr(c, addr_temp, gv);
            if (zero_cc_type_is_complex(&sym->type)) {
                /* Sprint 973: complex values are address-form (see
                 * ident lowering); returning the real half's bits
                 * made consumers dereference them as an address. */
                c->expr.is_float = 0;
                return addr_temp;
            }
            if (sym->type.tag == TYPE_ARRAY) {
                c->expr.is_float = 0;
                return addr_temp;
            }
            if (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) {
                if (sym->type.size <= 8) {
                    int val_temp = zc_alloc_temp(c);
                    ir_emit_load(c, val_temp, addr_temp, 0);
                    c->expr.is_float = 0;
                    return val_temp;
                } else if (sym->type.size <= 16) {
                    int val_temp = zc_alloc_temp(c);
                    ir_emit_load(c, val_temp, addr_temp, 0);
                    ir_emit_load(c, VREG_2, addr_temp, 8);
                    c->expr.is_float = 0;
                    return val_temp;
                } else {
                    c->expr.is_float = 0;
                    return addr_temp;
                }
            }
            int val_temp = zc_alloc_temp(c);
            /* Sprint 973: FP static literal loads in the FP register
             * class; a GPR load flagged is_float left consumers
             * reading an uninitialized XMM (`(static double){102}`
             * read as 0 / a stale value). */
            if (sym->type.tag == TYPE_FLOAT && sym->type.size == 4) {
                ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)addr_temp);
            } else if (sym->type.tag == TYPE_DOUBLE && sym->type.size == 8 &&
                       !sym->type.is_long_double) {
                ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)addr_temp);
            } else if (sym->type.size == 1) {
                ir_emit_load_byte(c, val_temp, addr_temp);
            } else if (sym->type.size == 2) {
                ir_emit_load_16(c, val_temp, addr_temp);
            } else if (sym->type.size == 4) {
                ir_emit_load_32(c, val_temp, addr_temp);
            } else {
                ir_emit_load(c, val_temp, addr_temp, 0);
            }
            c->expr.is_float = (sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE);
            return val_temp;
        }
        /* C99: zero-initialize entire object before designated/positional stores */
        size_t total_size = sym->type.size ? sym->type.size : 4;
        if (total_size > 0) {
            int zero_temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, zero_temp, 0);
            size_t offset = 0;
            while (offset < total_size) {
                size_t chunk = total_size - offset;
                if (chunk >= 8 && !zc_target_is_32bit(c)) chunk = 8;
                else if (chunk >= 4) chunk = 4;
                else if (chunk >= 2) chunk = 2;
                else chunk = 1;
                int32_t store_offset = -(sym->stack_offset - (int32_t)offset);
                if (chunk == 8) {
                    ir_emit_store(c, zero_temp, BE(c)->fp_reg, store_offset);
                } else if (chunk == 4) {
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, store_offset);
                    ir_emit_store_32(c, zero_temp, addr_temp);
                } else if (chunk == 2) {
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, store_offset);
                    ir_emit_store_16(c, zero_temp, addr_temp);
                } else {
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, store_offset);
                    ir_emit_store_byte(c, zero_temp, addr_temp);
                }
                offset += chunk;
            }
        }
        ASTRef cur_ref = node->left;
        size_t idx = 0;
        /* C11 6.7.9: a string literal initializing a char-array member
         * is expanded by the parser into a run of byte nodes sharing the
         * member designator; track the fill position within that member. */
        int32_t desig_char_member = -1;
        size_t desig_char_pos = 0;
        while (cur_ref != AST_NULL) {
            ZeroCCASTNode *elem_node = zero_cc_ast_get(arena, cur_ref);
            if (!elem_node) break;
            int val_temp = lower_expr(c, arena, cur_ref);
            TypeInfo *elem_reg_ti = ast_node_get_typeinfo(c, elem_node);
            size_t elem_reg_sz = elem_reg_ti ? type_size(elem_reg_ti) : 0;
            /* A two-register record result: any 9-16B value on 64-bit, a
             * 5-8B call result on RISC-V ILP32. */
            size_t pair_word = zc_target_is_32bit(c) ? 4 : 8;
            bool is_reg_struct16 =
                (!zc_target_is_32bit(c) || (c->tgt.isa == ISA_RISCV32 && elem_node->tag == NODE_CALL)) &&
                elem_reg_ti &&
                (elem_reg_ti->kind == TYPE_KIND_STRUCT || elem_reg_ti->kind == TYPE_KIND_UNION) &&
                elem_reg_sz > pair_word && elem_reg_sz <= 2 * pair_word &&
                !ast_expr_is_struct_addr(c, arena, cur_ref);
            int struct16_hi = TEMP_NONE;
            if (is_reg_struct16) {
                struct16_hi = zc_alloc_temp(c);
                ir_emit_mov_reg(c, struct16_hi, VREG_2);
            }
            /* Sprint 44: elements stamped with an absolute placement by
             * the brace-initializer parser (nested sub-aggregate
             * designators, .member[i], [i..j] ranges) bypass the
             * flat-leaf cursor logic below. */
            if ((elem_node->desig_idx & ZC_INIT_ABS_TAG) != 0) {
                size_t abs_off = ZC_INIT_ABS_OFF(elem_node->desig_idx);
                size_t abs_sz = ZC_INIT_ABS_SIZE(elem_node->desig_idx);
                int32_t abs_store_off = -(sym->stack_offset - (int32_t)abs_off);
                if (c->opts.ext80_long_double && (elem_node->flags & NODE_FLAG_ABS_EXT80)) {
                    int obj = zc_ext80_exp_convert(c, val_temp, elem_reg_ti);
                    int addr = zc_alloc_temp(c);
                    ir_emit_lea(c, addr, TEMP_NONE, abs_store_off);
                    zc_ext80_exp_copy(c, addr, obj);
                    c->expr.is_float = 0;
                    cur_ref = elem_node->next;
                    continue;
                }
                if ((elem_node->flags & NODE_FLAG_ABS_QUAD) &&
                    c->tgt.isa == ISA_X86_64 &&
                    zc_type_offset_is_complex(&sym->type, abs_off) &&
                    zc_type_offset_complex_esz(&sym->type, abs_off) == 16 &&
                    zc_type_offset_complex_half(&sym->type, abs_off) == 0) {
                    /* Sprint 1430: the leaf initializes a whole
                     * _Complex _Float128 object, not one quad part. */
                    int dst = zc_alloc_temp(c);
                    ir_emit_lea(c, dst, TEMP_NONE, abs_store_off);
                    zc_cx_f128_convert_store(c, dst, val_temp, elem_reg_ti,
                                             c->expr.is_float);
                    cur_ref = elem_node->next;
                    continue;
                }
                if (elem_node->flags & NODE_FLAG_ABS_QUAD) {
                    /* The ABS width caps at 8. Only a leaf selected as
                     * binary128 by the parser gets a full quad store. */
                    int obj = zc_f128_convert_temp(c, val_temp, elem_reg_ti);
                    int addr = zc_alloc_temp(c);
                    ir_emit_lea(c, addr, TEMP_NONE, abs_store_off);
                    zc_copy_quad_obj(c, obj, addr);
                    c->expr.is_float = 0;
                    cur_ref = elem_node->next;
                    continue;
                }
                if (ZC_INIT_IS_WIDE_BF(elem_node->desig_idx)) {
                    /* Sprint 113: wide bit-field (16-byte unit) - the
                     * RMW runs on a GPR128 (lo,hi). */
                    uint8_t boff = ZC_INIT_WB_BOFF(elem_node->desig_idx);
                    uint8_t bw = ZC_INIT_WB_BW(elem_node->desig_idx);
                    /* SSO + signedness derived from the target struct's
                     * member layout (no free stamp bits). */
                    bool bf_sso = false, bf_signed = false;
                    if (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) {
                        for (size_t bmi = 0; bmi < sym->type.member_count; bmi++) {
                            const ZeroCCStructMember *bmf = &sym->type.members[bmi];
                            if (bmf->is_bitfield && bmf->offset == abs_off) {
                                bf_sso = bmf->sso_be;
                                bf_signed = bmf->is_signed;
                                break;
                            }
                        }
                    }
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, abs_store_off);
                    if (zc_type_bf_is_bool(&sym->type, abs_off, boff))
                        val_temp = zc_bool_init_value(c, val_temp, elem_reg_ti);
                    if (bw <= 64 && !bf_sso && zc_target_is_32bit(c) &&
                        c->expr.is_128) {
                        /* Sprint 1002: __int128 RHS into a 33..64-bit
                         * field on ILP32 (slot address, not a pair). */
                        zc_bf_w32_i128_store(c, addr_temp, boff, bw, val_temp);
                        cur_ref = elem_node->next;
                        continue;
                    }
                    if (bw <= 64 && !bf_sso) {
                        /* Sprint 450: packed straddle across the
                         * 64-bit boundary - byte-window store (the
                         * 128-bit RMW has no 32-bit emitter). */
                        bool bf_wide = zc_target_is_32bit(c);
                        int v = val_temp;
                        if (bf_wide && !c->expr.is_64) {
                            int t = zc_alloc_temp(c);
                            if (bf_signed) ir_emit_sext32_64(c, t, v);
                            else ir_emit_zext32_64(c, t, v);
                            v = t;
                        }
                        uint64_t vmask = (bw >= 64) ? ~0ULL : ((1ULL << bw) - 1);
                        int vm_t = zc_alloc_temp(c);
                        if (bf_wide) ir_emit_mov64_imm(c, vm_t, (int64_t)vmask);
                        else ir_emit_mov_imm(c, vm_t, (int64_t)vmask);
                        int masked = zc_alloc_temp(c);
                        if (bf_wide) ir_emit_and64(c, masked, v, vm_t);
                        else ir_emit_and(c, masked, v, vm_t);
                        zc_bf_store_bytes(c, addr_temp, boff, bw, masked, bf_wide);
                        cur_ref = elem_node->next;
                        continue;
                    }
                    if (zc_target_is_32bit(c) && !bf_sso) {
                        /* Sprint 1002: bw > 64 on ILP32 - word-domain
                         * store (GPR128 RMW has no 32-bit emitter). */
                        int slot = c->expr.is_128 ? val_temp
                            : zc_w32_i128_from_scalar(c, val_temp,
                                                      c->expr.is_64,
                                                      !bf_signed);
                        zc_bf_w32_i128_store(c, addr_temp, boff, bw, slot);
                        cur_ref = elem_node->next;
                        continue;
                    }
                    int unit = zc_alloc_temp(c);
                    ir_emit_load128(c, unit, addr_temp);
                    if (bf_sso) unit = zc_emit_unit_bswap128(c, unit);
                    int val128 = val_temp;
                    if (!c->expr.is_128) {
                        int ext = zc_alloc_temp(c);
                        if (bf_signed) ir_emit_sext64_128(c, ext, val_temp);
                        else ir_emit_zext64_128(c, ext, val_temp);
                        val128 = ext;
                    }
                    uint64_t vm_hi = (bw >= 128) ? ~0ULL :
                                     (bw > 64 ? ((1ULL << (bw - 64)) - 1) : 0ULL);
                    int vm = zc_alloc_temp(c);
                    {
                        int vml = zc_alloc_temp(c); ir_emit_mov_imm(c, vml, (int64_t)~0ULL);
                        int vmh = zc_alloc_temp(c); ir_emit_mov_imm(c, vmh, (int64_t)vm_hi);
                        ir_emit_mk128(c, vm, vml, vmh);
                    }
                    int bits = zc_alloc_temp(c);
                    ir_emit_and128(c, bits, val128, vm);
                    uint64_t f_lo, f_hi;
                    if (boff == 0) { f_lo = ~0ULL; f_hi = vm_hi; }
                    else if (boff < 64) {
                        f_lo = ~0ULL << boff;
                        f_hi = (vm_hi << boff) | (~0ULL >> (64 - boff));
                    } else { f_lo = 0; f_hi = ~0ULL << (boff - 64); }
                    int cmask = zc_alloc_temp(c);
                    {
                        int cml = zc_alloc_temp(c); ir_emit_mov_imm(c, cml, (int64_t)~f_lo);
                        int cmh = zc_alloc_temp(c); ir_emit_mov_imm(c, cmh, (int64_t)~f_hi);
                        ir_emit_mk128(c, cmask, cml, cmh);
                    }
                    int cleared = zc_alloc_temp(c);
                    ir_emit_and128(c, cleared, unit, cmask);
                    if (boff > 0) {
                        int s_lo = zc_alloc_temp(c); ir_emit_lo128(c, s_lo, bits);
                        int s_hi = zc_alloc_temp(c); ir_emit_hi128(c, s_hi, bits);
                        int dlo = zc_alloc_temp(c), dhi = zc_alloc_temp(c);
                        zc_emit_128_shift(c, dlo, dhi, s_lo, s_hi, boff, TK_SHL, false);
                        bits = zc_alloc_temp(c); ir_emit_mk128(c, bits, dlo, dhi);
                    }
                    int comb = zc_alloc_temp(c);
                    ir_emit_or128(c, comb, cleared, bits);
                    if (bf_sso) comb = zc_emit_unit_bswap128(c, comb);
                    int saddr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, saddr_temp, TEMP_NONE, abs_store_off);
                    ir_emit_store128(c, comb, saddr_temp);
                    cur_ref = elem_node->next;
                    continue;
                }
                if (ZC_INIT_IS_BF(elem_node->desig_idx)) {
                    uint8_t boff = ZC_INIT_BF_BOFF(elem_node->desig_idx);
                    uint8_t bw = ZC_INIT_BF_BW(elem_node->desig_idx);
                    /* scalar_storage_order("big-endian"): derive from the
                     * target struct's member layout (no free stamp bit). */
                    bool bf_sso = false;
                    if (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) {
                        for (size_t bmi = 0; bmi < sym->type.member_count; bmi++) {
                            const ZeroCCStructMember *bmf = &sym->type.members[bmi];
                            if (bmf->is_bitfield && bmf->offset == abs_off && bmf->sso_be) {
                                bf_sso = true;
                                break;
                            }
                        }
                    }
                    if (zc_type_bf_is_bool(&sym->type, abs_off, boff))
                        val_temp = zc_bool_init_value(c, val_temp, elem_reg_ti);
                    if (zc_target_is_32bit(c) && !bf_sso && bw > 32 &&
                        (c->expr.is_128 ||
                         (elem_reg_ti && elem_reg_ti->kind == TYPE_KIND_INT128))) {
                        /* Sprint 1002: __int128 field 33..64 bits,
                         * ILP32 word-domain store. */
                        bool bf_signed = false;
                        if (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) {
                            for (size_t bmi = 0; bmi < sym->type.member_count; bmi++) {
                                const ZeroCCStructMember *bmf = &sym->type.members[bmi];
                                if (bmf->is_bitfield && bmf->offset == abs_off &&
                                    bmf->bit_offset == boff) {
                                    bf_signed = bmf->is_signed;
                                    break;
                                }
                            }
                        }
                        int slot = c->expr.is_128 ? val_temp
                            : zc_w32_i128_from_scalar(c, val_temp,
                                                      c->expr.is_64,
                                                      !bf_signed);
                        int addr_temp = zc_alloc_temp(c);
                        ir_emit_lea(c, addr_temp, TEMP_NONE, abs_store_off);
                        zc_bf_w32_i128_store(c, addr_temp, boff, bw, slot);
                        cur_ref = elem_node->next;
                        continue;
                    }
                    uint64_t vmask = (bw >= 64) ? ~0ULL : ((1ULL << bw) - 1);
                    uint64_t fmask = (bw >= 64) ? ~0ULL : (vmask << boff);
                    /* Sprint 450: an 8-byte container on a 32-bit
                     * target is a GPR64 pair (load64/store64 + *64
                     * ops); on 64-bit targets deref/store_64 + plain
                     * ops (OP_LOAD64 has no 64-bit emitter). */
                    bool bf_wide = abs_sz > 4 && zc_target_is_32bit(c);
                    if (bf_wide && !c->expr.is_64) {
                        int t = zc_alloc_temp(c);
                        ir_emit_sext32_64(c, t, val_temp);
                        val_temp = t;
                    }
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, abs_store_off);
                    int cur_temp = zc_alloc_temp(c);
                    if (abs_sz == 1) ir_emit_load_byte(c, cur_temp, addr_temp);
                    else if (abs_sz == 2) ir_emit_load_16(c, cur_temp, addr_temp);
                    else if (abs_sz == 4) ir_emit_load_32(c, cur_temp, addr_temp);
                    else if (bf_wide) ir_emit_load64(c, cur_temp, addr_temp, 0);
                    else ir_emit_deref(c, cur_temp, addr_temp);
                    if (bf_sso) {
                        cur_temp = zc_emit_unit_bswap(c, cur_temp, (int)abs_sz);
                    }
                    int cmask_temp = zc_alloc_temp(c);
                    if (bf_wide) ir_emit_mov64_imm(c, cmask_temp, (int64_t)(~fmask));
                    else ir_emit_mov_imm(c, cmask_temp, (int64_t)(~fmask));
                    int cleared_temp = zc_alloc_temp(c);
                    if (bf_wide) ir_emit_and64(c, cleared_temp, cur_temp, cmask_temp);
                    else ir_emit_and(c, cleared_temp, cur_temp, cmask_temp);
                    int vmask_temp = zc_alloc_temp(c);
                    if (bf_wide) ir_emit_mov64_imm(c, vmask_temp, (int64_t)vmask);
                    else ir_emit_mov_imm(c, vmask_temp, (int64_t)vmask);
                    int mval_temp = zc_alloc_temp(c);
                    if (bf_wide) ir_emit_and64(c, mval_temp, val_temp, vmask_temp);
                    else ir_emit_and(c, mval_temp, val_temp, vmask_temp);
                    if (boff > 0) {
                        int sh_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, sh_temp, (int32_t)boff);
                        int shval_temp = zc_alloc_temp(c);
                        if (bf_wide) ir_emit_shl64(c, shval_temp, mval_temp, sh_temp);
                        else ir_emit_shl(c, shval_temp, mval_temp, sh_temp);
                        mval_temp = shval_temp;
                    }
                    int new_temp = zc_alloc_temp(c);
                    if (bf_wide) ir_emit_or64(c, new_temp, cleared_temp, mval_temp);
                    else ir_emit_or(c, new_temp, cleared_temp, mval_temp);
                    if (bf_sso) {
                        new_temp = zc_emit_unit_bswap(c, new_temp, (int)abs_sz);
                    }
                    int saddr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, saddr_temp, TEMP_NONE, abs_store_off);
                    if (abs_sz == 1) ir_emit_store_byte(c, new_temp, saddr_temp);
                    else if (abs_sz == 2) ir_emit_store_16(c, new_temp, saddr_temp);
                    else if (abs_sz == 4) ir_emit_store_32(c, new_temp, saddr_temp);
                    else if (bf_wide) ir_emit_store64(c, new_temp, saddr_temp, 0);
                    else ir_emit_store_64(c, new_temp, saddr_temp);
                    cur_ref = elem_node->next;
                    continue;
                }
                /* Struct element whose RHS lowers to an address (a struct
                 * member like `s->d` in `{ ..., s->d }`): copy the whole
                 * element, not the 8-byte pointer (c-torture 20071202-1).
                 * The ABS size code caps at 8, so recover the true member
                 * size from the type layout when the target is a struct. */
                /* Sprint 537: same for a whole-vector element into a
                 * vector member/element - the value is address-form
                 * and the stamp caps at 8, so copy the full object
                 * (size from the member layout / element type). */
                /* A local identifier lowers to its first value word, not
                 * its address, even when the initializer parser stamps a
                 * whole struct/union member. Copy that source from its
                 * storage, just as for multiword struct assignment. */
                ZeroCCSym *local = elem_node->tag == NODE_IDENT
                    ? zero_cc_find_local(c, elem_node->s.str) : NULL;
                bool local_aggregate = local && !local->is_extern &&
                    zero_cc_type_is_struct_or_union(&local->type) &&
                    local->type.size > zc_struct_value_max(c);
                bool vec_elem = ast_expr_is_vector_addr(c, arena, cur_ref);
                /* A record value fills its whole subobject, however small
                 * the leaf stamp is (array element, odd first member). */
                size_t agg_sz = zc_init_record_size(elem_reg_ti);
                if (local_aggregate || ((abs_sz >= 8 || agg_sz) && ast_expr_is_struct_addr(c, arena, cur_ref)) ||
                    vec_elem) {
                    size_t real_sz = local_aggregate ? local->type.size : agg_sz ? agg_sz : abs_sz;
                    if (vec_elem) {
                        TypeInfo *vti = ast_node_get_typeinfo(c, elem_node);
                        if (vti && type_size(vti) > 0) real_sz = type_size(vti);
                    }
                    if (!local_aggregate && (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION)) {
                        for (size_t mi = 0; mi < sym->type.member_count; mi++) {
                            if (sym->type.members[mi].offset == abs_off) {
                                if (sym->type.members[mi].tag == TYPE_STRUCT ||
                                    sym->type.members[mi].tag == TYPE_UNION) {
                                    real_sz = sym->type.members[mi].size;
                                }
                                break;
                            }
                        }
                    }
                    if (sym->type.size > abs_off &&
                        real_sz > sym->type.size - abs_off)
                        real_sz = sym->type.size - abs_off;
                    int dst_t = zc_alloc_temp(c);
                    ir_emit_lea(c, dst_t, TEMP_NONE, abs_store_off);
                    zero_cc_emit_struct_copy_to_addr(c, arena, dst_t, real_sz, cur_ref, val_temp);
                    c->expr.is_float = 0;
                    cur_ref = elem_node->next;
                    continue;
                }
                if (zc_init_record_in_reg(c, agg_sz)) {
                    int dst_t = zc_alloc_temp(c);
                    ir_emit_lea(c, dst_t, TEMP_NONE, abs_store_off);
                    zc_store_low_bytes(c, val_temp, dst_t, agg_sz);
                    cur_ref = elem_node->next;
                    continue;
                }
                if (is_reg_struct16) {
                    ir_emit_store(c, val_temp, BE(c)->fp_reg, abs_store_off);
                    int dst_hi = zc_alloc_temp(c);
                    ir_emit_lea(c, dst_hi, TEMP_NONE, abs_store_off + (int32_t)pair_word);
                    zc_store_low_bytes(c, struct16_hi, dst_hi, elem_reg_sz - pair_word);
                    c->expr.is_float = 0;
                    cur_ref = elem_node->next;
                    continue;
                }
                if (abs_sz == 2 && zc_type_offset_is_half(&sym->type, abs_off))
                    val_temp = zc_half_init_bits(c, val_temp);
                if (abs_sz == 2 && zc_type_offset_is_bf16(&sym->type, abs_off))
                    val_temp = zc_bf16_init_bits(c, val_temp);
                ZeroTypeTag abs_i128 = zc_type_offset_int128_tag(&sym->type, abs_off);
                if (abs_i128 != TYPE_VOID) {
                    if (zc_store_w32_i128_init(c, abs_i128, elem_reg_ti, val_temp, abs_store_off)) {
                        cur_ref = elem_node->next;
                        continue;
                    }
                    /* __int128 element: the ABS size code caps at 8,
                     * so store the full 16-byte value. An FP element
                     * converts to int64 first; a narrower integer
                     * element widens (sign/zero per its type). */
                    if (c->expr.is_float) {
                        int conv = zc_alloc_temp(c);
                        ir_emit_cvttsd2si(c, (uint32_t)conv, (uint32_t)val_temp);
                        val_temp = conv;
                        c->expr.is_float = 0;
                    }
                    if (!c->expr.is_128) {
                        TypeInfo *eti = ast_node_get_typeinfo(c, elem_node);
                        int w128 = zc_alloc_temp(c);
                        if (eti && (eti->modifiers & TYPE_MOD_UNSIGNED))
                            ir_emit_zext64_128(c, w128, val_temp);
                        else
                            ir_emit_sext64_128(c, w128, val_temp);
                        val_temp = w128;
                    }
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, abs_store_off);
                    ir_emit_store128(c, val_temp, addr_temp);
                    c->expr.is_float = 0;
                    c->expr.is_128 = 0;
                    cur_ref = elem_node->next;
                    continue;
                }
                int dec_w = zc_dec_active(c)
                    ? zc_type_offset_decimal_width(&sym->type, abs_off) : 0;
                if (dec_w) {
                    /* Decimal element: copy its BID object bytes
                     * (Sprint 531: _Decimal32/64 leaves too, not
                     * only the 16-byte _Decimal128 form). */
                    TypeInfo *eti = ast_node_get_typeinfo(c, elem_node);
                    int obj = zc_dec_from_value(c, val_temp, eti, dec_w);
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, abs_store_off);
                    if (dec_w == 128) {
                        int t128 = zc_alloc_temp(c);
                        ir_emit_load128(c, t128, obj);
                        ir_emit_store128(c, t128, addr_temp);
                    } else if (dec_w == 64) {
                        /* Decimal64 value form is an FP temp holding
                         * the BID bits; decimal32 is GPR bits. */
                        ir_emit_vstoresd(c, (uint32_t)addr_temp, (uint32_t)obj);
                    } else {
                        ir_emit_store_32(c, obj, addr_temp);
                    }
                    c->expr.is_float = 0;
                    cur_ref = elem_node->next;
                    continue;
                }
                /* A nested union can also expose its first (quad) member
                 * to the generic width lookup. A genuine quad was already
                 * handled by its stamp; don't infer double from that alias. */
                bool abs_is_float = (elem_node->flags & NODE_FLAG_ABS_FLOAT) ||
                    (sym->type.tag != TYPE_UNION &&
                     !zc_type_offset_is_float128(c, &sym->type, abs_off) &&
                     zc_type_offset_is_float(&sym->type, abs_off));
                {
                    /* Complex initializer element: the value is
                     * address-form. A complex leaf takes both parts
                     * (converted); a scalar leaf takes the conversion
                     * (real part / either-part-nonzero for _Bool). A
                     * scalar into a complex leaf becomes (value, 0).
                     * The generic path converted the object address. */
                    TypeInfo *elem_ti_cx = ast_node_get_typeinfo(c, elem_node);
                    bool elem_cx = elem_ti_cx && elem_ti_cx->kind == TYPE_KIND_COMPLEX;
                    bool leaf_cx = zc_type_offset_is_complex(&sym->type, abs_off);
                    if (leaf_cx) {
                        int dst_half = zc_type_offset_complex_half(&sym->type, abs_off);
                        if (dst_half) abs_is_float = true;
                        size_t dst_esz = zc_type_offset_complex_esz(&sym->type, abs_off);
                        if (dst_esz == 0) dst_esz = abs_sz / 2;
                        if (dst_esz == 0) dst_esz = 8;
                        if (c->opts.ext80_long_double && dst_esz == 16 &&
                            dst_half == 3 &&
                            !zc_type_offset_is_float128(c, &sym->type, abs_off)) {
                            /* x86-64 `_Complex long double`: both parts are ext80
                             * objects, not the double model in a 16-byte slot. */
                            int obj = zc_ext80_complex_value(c, val_temp, elem_ti_cx);
                            int dst = zc_alloc_temp(c);
                            ir_emit_lea(c, dst, TEMP_NONE, abs_store_off);
                            zc_emit_mem_copy(c, obj, dst, 32);
                            c->expr.is_float = 0;
                            cur_ref = elem_node->next;
                            continue;
                        }
                        const TypeInfo *src_part = elem_cx ? elem_ti_cx->details.array.base : NULL;
                        if (dst_esz == 16 && dst_half == 0 &&
                            c->tgt.isa == ISA_X86_64) {
                            /* Sprint 1430: whole _Complex _Float128 leaf. */
                            int dst = zc_alloc_temp(c);
                            ir_emit_lea(c, dst, TEMP_NONE, abs_store_off);
                            zc_cx_f128_convert_store(c, dst, val_temp,
                                                     elem_ti_cx,
                                                     c->expr.is_float);
                            cur_ref = elem_node->next;
                            continue;
                        }
                        if (abs_is_float && zc_rv_cx_quad_storage(c, dst_esz) &&
                            (!elem_cx || zc_ti_is_quad(c, src_part))) {
                            int dst = zc_alloc_temp(c);
                            ir_emit_lea(c, dst, TEMP_NONE, abs_store_off);
                            if (elem_cx) zc_emit_mem_copy(c, val_temp, dst, 32);
                            else zc_init_rv_quad_complex(c, dst, zc_f128_convert_temp(c, val_temp, elem_ti_cx));
                            c->expr.is_float = 0;
                            cur_ref = elem_node->next;
                            continue;
                        }
                        int rh, li;
                        if (elem_cx) {
                            const TypeInfo *el = elem_ti_cx->details.array.base;
                            size_t src_esz = el ? type_size(el) : 8;
                            int src_half = zc_cx_elem_half_ti(el);
                            bool src_fp = el ? zc_cx_elem_fp_ti(el) : true;
                            rh = zc_alloc_temp(c); li = zc_alloc_temp(c);
                            int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)src_esz);
                            int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, val_temp, o2);
                            if (src_fp) {
                                rh = zc_cx_load_fp_part(c, val_temp, src_esz, src_half);
                                li = zc_cx_load_fp_part(c, a2, src_esz, src_half);
                            } else {
                                if (src_esz == 1) { ir_emit_load_byte(c, rh, val_temp); ir_emit_load_byte(c, li, a2); }
                                else if (src_esz == 2) { ir_emit_load_16(c, rh, val_temp); ir_emit_load_16(c, li, a2); }
                                else if (src_esz == 4) { ir_emit_load_32(c, rh, val_temp); ir_emit_load_32(c, li, a2); }
                                else { ir_emit_deref(c, rh, val_temp); ir_emit_deref(c, li, a2); }
                                if (el) { lower_extend_narrow(c, rh, el); lower_extend_narrow(c, li, el); }
                            }
                            if (src_fp && !abs_is_float) {
                                int irh = zc_alloc_temp(c), ili = zc_alloc_temp(c);
                                ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = irh,
                                                   .temp_src1 = rh, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                                ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = ili,
                                                   .temp_src1 = li, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                                rh = irh; li = ili;
                            } else if (!src_fp && abs_is_float) {
                                int frh = zc_alloc_temp(c), fli = zc_alloc_temp(c);
                                ir_emit_cvtsi2sd(c, (uint32_t)frh, (uint32_t)rh);
                                ir_emit_cvtsi2sd(c, (uint32_t)fli, (uint32_t)li);
                                rh = frh; li = fli;
                            }
                        } else if (c->expr.is_float) {
                            rh = val_temp;
                            li = zc_alloc_temp(c);
                            if (abs_is_float) {
                                ir_emit_fmov_imm(c, (uint32_t)li,
                                                 (int64_t)zc_rodata_double_offset(c, 0.0));
                            } else {
                                int irh = zc_alloc_temp(c);
                                ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = irh,
                                                   .temp_src1 = rh, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                                rh = irh;
                                ir_emit_mov_imm(c, li, 0);
                            }
                        } else {
                            rh = val_temp;
                            li = zc_alloc_temp(c);
                            if (abs_is_float) {
                                int frh = zc_alloc_temp(c);
                                ir_emit_cvtsi2sd(c, (uint32_t)frh, (uint32_t)rh);
                                rh = frh;
                                /* Sprint 522: materialize li only in the
                                 * destination register class. Defining the
                                 * same temp with MOV_IMM and FMOV_IMM made
                                 * regalloc assign an FP register whose number
                                 * the GPR emitter then rendered as %rsp for
                                 * `{1+0i, 0}` followed by a[0] *= cx. */
                                ir_emit_fmov_imm(c, (uint32_t)li,
                                                 (int64_t)zc_rodata_double_offset(c, 0.0));
                            } else {
                                ir_emit_mov_imm(c, li, 0);
                            }
                        }
                        int dst_addr = zc_alloc_temp(c);
                        ir_emit_lea(c, dst_addr, TEMP_NONE, abs_store_off);
                        int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)dst_esz);
                        int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, dst_addr, o2);
                        if (abs_is_float) {
                            zc_cx_store_fp_part(c, dst_addr, rh, dst_esz, dst_half);
                            zc_cx_store_fp_part(c, a2, li, dst_esz, dst_half);
                        } else {
                            if (dst_esz == 1) { ir_emit_store_byte(c, rh, dst_addr); ir_emit_store_byte(c, li, a2); }
                            else if (dst_esz == 2) { ir_emit_store_16(c, rh, dst_addr); ir_emit_store_16(c, li, a2); }
                            else if (dst_esz == 4) { ir_emit_store_32(c, rh, dst_addr); ir_emit_store_32(c, li, a2); }
                            else { ir_emit_store_64(c, rh, dst_addr); ir_emit_store_64(c, li, a2); }
                        }
                        c->expr.is_float = 0;
                        cur_ref = elem_node->next;
                        continue;
                    }
                    if (elem_cx) {
                        val_temp = zc_complex_to_scalar(
                            c, val_temp, elem_ti_cx, abs_is_float,
                            zc_type_offset_is_bool(&sym->type, abs_off),
                            abs_sz, false);
                    }
                }
                if (abs_is_float && !c->expr.is_float) {
                    val_temp = zc_emit_int_to_fp(c, val_temp, ast_node_get_typeinfo(c, elem_node), abs_sz == 4);
                } else if (!abs_is_float && c->expr.is_float) {
                    /* Sprint 531: _Bool leaf converts != 0, not trunc. */
                    if (zc_type_offset_is_bool(&sym->type, abs_off)) {
                        val_temp = lower_bool_from_double(c, val_temp);
                    } else {
                        val_temp = zc_emit_fp_to_int(c, val_temp, abs_sz,
                            zc_type_offset_is_unsigned(&sym->type, abs_off));
                    }
                    c->expr.is_float = 0;
                } else if (!abs_is_float && !c->expr.is_float &&
                           zc_type_offset_is_bool(&sym->type, abs_off)) {
                    lower_bool_normalize(c, val_temp);
                }

                if (abs_sz == 1) {
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, abs_store_off);
                    ir_emit_store_byte(c, val_temp, addr_temp);
                } else if (abs_sz == 2) {
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, abs_store_off);
                    ir_emit_store_16(c, val_temp, addr_temp);
                } else if (abs_sz == 4) {
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, abs_store_off);
                    if (abs_is_float) {
                        ir_emit_vstoress(c, (uint32_t)addr_temp, (uint32_t)val_temp);
                        c->expr.is_float = 0;
                    } else {
                        ir_emit_store_32(c, val_temp, addr_temp);
                    }
                } else {
                    if (abs_is_float) {
                        int addr_temp = zc_alloc_temp(c);
                        ir_emit_lea(c, addr_temp, TEMP_NONE, abs_store_off);
                        ir_emit_vstoresd(c, (uint32_t)addr_temp, (uint32_t)val_temp);
                        c->expr.is_float = 0;
                    } else if (zc_store_i64_leaf32(c, elem_node, val_temp, abs_store_off, abs_sz)) {
                        c->expr.is_float = 0;
                    } else {
                        ir_emit_store(c, val_temp, BE(c)->fp_reg, abs_store_off);
                    }
                }
                cur_ref = elem_node->next;
                continue;
            }
            size_t elem_offset = 0;
            size_t elem_size = 4;
            bool elem_is_float = false;
            if (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) {
                if ((elem_node->flags & NODE_FLAG_DESIGNATED) != 0) {
                    size_t m_idx = (size_t)elem_node->desig_idx;
                    if (m_idx < sym->type.member_count) {
                        if (sym->type.members[m_idx].is_flexible) {
                            diag_report_error_at_token(c,
                                "initialization of flexible array member '%s'",
                                sym->type.members[m_idx].name);
                            return TEMP_NONE;
                        }
                        const ZeroCCStructMember *dm = &sym->type.members[m_idx];
                        if (dm->tag == TYPE_ARRAY && dm->base &&
                            (dm->base->tag == TYPE_INT8 || dm->base->tag == TYPE_UINT8)) {
                            /* Byte node of an expanded string literal: one
                             * byte per node, consecutive within member. */
                            if ((int32_t)m_idx == desig_char_member) {
                                desig_char_pos++;
                            } else {
                                desig_char_member = (int32_t)m_idx;
                                desig_char_pos = 0;
                            }
                            if (desig_char_pos >= dm->size) {
                                cur_ref = elem_node->next; /* past member end */
                                continue;
                            }
                            elem_offset = dm->offset + desig_char_pos;
                            elem_size = 1;
                        } else {
                            elem_offset = dm->offset;
                            elem_size = dm->size;
                            elem_is_float = (dm->tag == TYPE_FLOAT || dm->tag == TYPE_DOUBLE);
                        }
                    }
                } else {
                    size_t cur_leaf = 0;
                    const char *flex_name = NULL;
                    if (!zc_struct_resolve_scalar_leaf(&sym->type, idx, &cur_leaf, 0, &elem_offset, &elem_size, &flex_name, &elem_is_float)) {
                        if (flex_name) {
                            diag_report_error_at_token(c,
                                "initialization of flexible array member '%s'",
                                flex_name);
                            return TEMP_NONE;
                        }
                    }
                }
            } else if (sym->type.tag == TYPE_ARRAY) {
                size_t a_idx = idx;
                if ((elem_node->flags & NODE_FLAG_DESIGNATED) != 0) {
                    a_idx = (size_t)elem_node->desig_idx;
                    idx = a_idx;
                }
                size_t off, sz;
                /* Positional elements are flattened by the parser to
                 * leaf level: place by leaf index.  Designated [idx]
                 * names an ELEMENT, so map it to the element's first
                 * leaf (1-D scalar arrays: identical to before). */
                size_t leaf_idx;
                if ((elem_node->flags & NODE_FLAG_DESIGNATED) &&
                    sym->type.base) {
                    size_t per = zc_object_count_scalar_leaves(sym->type.base);
                    leaf_idx = a_idx * (per ? per : 1);
                } else {
                    leaf_idx = idx;
                }
                if (zc_object_resolve_scalar_leaf(&sym->type, leaf_idx, &off, &sz, &elem_is_float)) {
                    elem_offset = off;
                    elem_size = sz;
                } else {
                    size_t unit_sz = (sym->type.base && sym->type.base->size > 0) ? sym->type.base->size : 4;
                    elem_offset = a_idx * unit_sz;
                    elem_size = unit_sz;
                    elem_is_float = (sym->type.base && (sym->type.base->tag == TYPE_FLOAT || sym->type.base->tag == TYPE_DOUBLE));
                }
            } else if (sym->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&sym->type)) {
                /* GNU vector: lanes at idx * elem_size */
                size_t unit_sz = (sym->type.base && sym->type.base->size > 0) ? sym->type.base->size : 4;
                elem_offset = idx * unit_sz;
                elem_size = unit_sz;
                elem_is_float = (sym->type.base && (sym->type.base->tag == TYPE_FLOAT || sym->type.base->tag == TYPE_DOUBLE));
            } else {
                elem_offset = 0;
                elem_size = sym->type.size ? sym->type.size : 4;
                elem_is_float = (sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE);
            }
            int32_t store_offset = -(sym->stack_offset - (int32_t)elem_offset);
            /* Struct element from an address (`s->d`): copy it whole,
             * not the 8-byte pointer (c-torture 20071202-1). */
            size_t agg_sz = zc_init_record_size(elem_reg_ti);
            if ((elem_size >= 8 || agg_sz) && ast_expr_is_struct_addr(c, arena, cur_ref)) {
                size_t copy_sz = agg_sz ? agg_sz : elem_size;
                if (sym->type.size > elem_offset && copy_sz > sym->type.size - elem_offset)
                    copy_sz = sym->type.size - elem_offset;
                int dst_t = zc_alloc_temp(c);
                ir_emit_lea(c, dst_t, TEMP_NONE, store_offset);
                zero_cc_emit_struct_copy_to_addr(c, arena, dst_t, copy_sz, cur_ref, val_temp);
                c->expr.is_float = 0;
                idx++;
                cur_ref = elem_node->next;
                continue;
            }
            if (zc_init_record_in_reg(c, agg_sz)) {
                int dst_t = zc_alloc_temp(c);
                ir_emit_lea(c, dst_t, TEMP_NONE, store_offset);
                zc_store_low_bytes(c, val_temp, dst_t, agg_sz);
                idx++;
                cur_ref = elem_node->next;
                continue;
            }
            if (is_reg_struct16) {
                ir_emit_store(c, val_temp, BE(c)->fp_reg, store_offset);
                int dst_hi = zc_alloc_temp(c);
                ir_emit_lea(c, dst_hi, TEMP_NONE, store_offset + (int32_t)pair_word);
                zc_store_low_bytes(c, struct16_hi, dst_hi, elem_reg_sz - pair_word);
                c->expr.is_float = 0;
                idx++;
                cur_ref = elem_node->next;
                continue;
            }
            if (c->tgt.isa == ISA_X86_64 &&
                zc_type_offset_is_complex(&sym->type, elem_offset) &&
                zc_type_offset_complex_esz(&sym->type, elem_offset) == 16 &&
                zc_type_offset_complex_half(&sym->type, elem_offset) == 0) {
                /* Sprint 1430: whole _Complex _Float128 leaf (flat path). */
                int dst = zc_alloc_temp(c);
                ir_emit_lea(c, dst, TEMP_NONE, store_offset);
                zc_cx_f128_convert_store(c, dst, val_temp, elem_reg_ti,
                                         c->expr.is_float);
                idx += 2;
                cur_ref = elem_node->next;
                continue;
            }
            if (c->opts.ext80_long_double && elem_is_float) {
                ZcInitTarget it = {0};
                size_t leaf = idx;
                bool named = elem_node->flags & NODE_FLAG_DESIGNATED;
                bool record = sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION;
                if (named && record && (size_t)elem_node->desig_idx < sym->type.member_count) {
                    it.val_type = zc_init_member_value_type(&sym->type.members[elem_node->desig_idx]);
                    it.is_scalar = true;
                } else {
                    if (named && sym->type.tag == TYPE_ARRAY && sym->type.base)
                        leaf *= zc_object_count_scalar_leaves(sym->type.base);
                    (void)zc_init_resolve_positional(&sym->type, &leaf, 0, 0, &it, NULL, 0, 0);
                }
                if (zc_init_target_is_ext80(c, &it)) {
                    int obj = zc_ext80_exp_convert(c, val_temp, elem_reg_ti);
                    int addr = zc_alloc_temp(c);
                    ir_emit_lea(c, addr, TEMP_NONE, store_offset);
                    zc_ext80_exp_copy(c, addr, obj);
                    c->expr.is_float = 0;
                    cur_ref = elem_node->next;
                    idx++;
                    continue;
                }
            }
            if (elem_size == 2 && zc_type_offset_is_half(&sym->type, elem_offset))
                val_temp = zc_half_init_bits(c, val_temp);
            if (elem_size == 2 && zc_type_offset_is_bf16(&sym->type, elem_offset))
                val_temp = zc_bf16_init_bits(c, val_temp);
            bool elem_is_f128 = elem_size == 16 && zc_f128_active(c) &&
                                zc_type_offset_is_float128(c, &sym->type, elem_offset);
            int elem_dec_w = zc_dec_active(c)
                ? zc_type_offset_decimal_width(&sym->type, elem_offset) : 0;
            bool elem_is_d128 = elem_dec_w == 128;
            ZeroTypeTag elem_i128 = elem_size == 16
                ? zc_type_offset_int128_tag(&sym->type, elem_offset) : TYPE_VOID;
            bool elem_is_i128 = elem_i128 != TYPE_VOID;
            if (elem_is_i128 && zc_store_w32_i128_init(c, elem_i128, elem_reg_ti, val_temp, store_offset)) {
                idx++;
                cur_ref = elem_node->next;
                continue;
            }
            if (!elem_is_f128 && !elem_dec_w && elem_is_float && !c->expr.is_float) {
                val_temp = zc_emit_int_to_fp(c, val_temp, ast_node_get_typeinfo(c, elem_node), elem_size == 4);
            } else if (!elem_is_f128 && !elem_dec_w && !elem_is_float && c->expr.is_float) {
                if (zc_type_offset_is_bool(&sym->type, elem_offset)) {
                    val_temp = lower_bool_from_double(c, val_temp);
                } else {
                    val_temp = zc_emit_fp_to_int(c, val_temp, elem_size,
                        zc_type_offset_is_unsigned(&sym->type, elem_offset));
                }
                c->expr.is_float = 0;
            } else if (!elem_is_f128 && !elem_dec_w && !elem_is_float &&
                       !c->expr.is_float &&
                       zc_type_offset_is_bool(&sym->type, elem_offset)) {
                lower_bool_normalize(c, val_temp);
            }
            /* Float elements: width-correct VSTORESS/VSTORESD, not GPR stores. */
            if (elem_is_f128) {
                /* __float128 leaf (quad model): convert the element
                 * to an address-form quad object and copy its full
                 * 16 bytes (the generic path would vstoresd the
                 * double model into the low half only). */
                TypeInfo *eti = ast_node_get_typeinfo(c, elem_node);
                int obj = zc_f128_convert_temp(c, val_temp, eti);
                int addr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, addr_temp, TEMP_NONE, store_offset);
                zc_copy_quad_obj(c, obj, addr_temp);
            } else if (elem_dec_w) {
                /* Decimal leaf: copy its BID object bytes (Sprint
                 * 531: _Decimal32/64 as well as _Decimal128). */
                TypeInfo *eti = ast_node_get_typeinfo(c, elem_node);
                int obj = zc_dec_from_value(c, val_temp, eti, elem_dec_w);
                int addr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, addr_temp, TEMP_NONE, store_offset);
                if (elem_dec_w == 128) {
                    int t128 = zc_alloc_temp(c);
                    ir_emit_load128(c, t128, obj);
                    ir_emit_store128(c, t128, addr_temp);
                } else if (elem_dec_w == 64) {
                    ir_emit_vstoresd(c, (uint32_t)addr_temp, (uint32_t)obj);
                } else {
                    ir_emit_store_32(c, obj, addr_temp);
                }
                c->expr.is_float = 0;
            } else if (elem_is_i128) {
                /* __int128 leaf: store the full 16-byte value (the
                 * generic path stores only the low 8). An FP source
                 * was converted to int64 by the block above; a
                 * narrower integer source widens per its signedness. */
                if (!c->expr.is_128) {
                    TypeInfo *eti = ast_node_get_typeinfo(c, elem_node);
                    int w128 = zc_alloc_temp(c);
                    if (eti && (eti->modifiers & TYPE_MOD_UNSIGNED))
                        ir_emit_zext64_128(c, w128, val_temp);
                    else
                        ir_emit_sext64_128(c, w128, val_temp);
                    val_temp = w128;
                }
                int addr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, addr_temp, TEMP_NONE, store_offset);
                ir_emit_store128(c, val_temp, addr_temp);
                c->expr.is_float = 0;
                c->expr.is_128 = 0;
            } else if (elem_size == 1) {
                int addr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, addr_temp, TEMP_NONE, store_offset);
                ir_emit_store_byte(c, val_temp, addr_temp);
            } else if (elem_size == 2) {
                int addr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, addr_temp, TEMP_NONE, store_offset);
                ir_emit_store_16(c, val_temp, addr_temp);
            } else if (elem_size == 4) {
                int addr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, addr_temp, TEMP_NONE, store_offset);
                if (elem_is_float) {
                    ir_emit_vstoress(c, (uint32_t)addr_temp, (uint32_t)val_temp);
                    c->expr.is_float = 0;
                } else {
                    ir_emit_store_32(c, val_temp, addr_temp);
                }
            } else {
                if (elem_is_float) {
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, store_offset);
                    ir_emit_vstoresd(c, (uint32_t)addr_temp, (uint32_t)val_temp);
                    c->expr.is_float = 0;
                } else if (zc_store_i64_leaf32(c, elem_node, val_temp, store_offset, elem_size)) {
                    c->expr.is_float = 0;
                } else {
                    ir_emit_store(c, val_temp, BE(c)->fp_reg, store_offset);
                }
            }
            idx++;
            cur_ref = elem_node->next;
        }
        if (zero_cc_type_is_complex(&sym->type)) {
            /* Sprint 973: complex compound literal is address-form,
             * like a complex local/vector: consumers (assignment,
             * __real__/__imag__, calls, binops) load both halves
             * through the address. The generic scalar tail loaded
             * only the real half's bits as a GPR value, so
             * `(double _Complex){3}` read as 0 and part access
             * dereferenced the bits and segfaulted. */
            int ptr_temp = zc_alloc_temp(c);
            ir_emit_lea(c, ptr_temp, BE(c)->fp_reg, -sym->stack_offset);
            c->expr.is_float = 0;
            return ptr_temp;
        } else if (sym->type.tag == TYPE_ARRAY) {
            int ptr_temp = zc_alloc_temp(c);
            ir_emit_lea(c, ptr_temp, BE(c)->fp_reg, -sym->stack_offset);
            c->expr.is_float = 0;
            return ptr_temp;
        } else if (sym->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&sym->type)) {
            /* GNU vector compound literal: the value is in place; consumers
             * (binops, calls, assignments) read lanes through the address. */
            int ptr_temp = zc_alloc_temp(c);
            ir_emit_lea(c, ptr_temp, BE(c)->fp_reg, -sym->stack_offset);
            c->expr.is_float = 0;
            return ptr_temp;
        } else if (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) {
            if (sym->type.size > (size_t)zc_target_ret_struct_max_regs_size(c)) {
                /* Sprint 450: above the register-return limit the
                 * compound literal is address-form (matching
                 * ast_expr_is_struct_addr); returning the first word
                 * as a value made consumers dereference it as an
                 * address on aarch32/riscv32. */
                int ptr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, ptr_temp, BE(c)->fp_reg, -sym->stack_offset);
                c->expr.is_float = 0;
                return ptr_temp;
            } else if (zc_abi_record_in_memory(c, ast_node_get_typeinfo(c, node))) {
                int ptr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, ptr_temp, BE(c)->fp_reg, -sym->stack_offset);
                c->expr.is_float = 0;
                return ptr_temp;
            } else if (sym->type.size <= 8) {
                int val_temp = zc_alloc_temp(c);
                ir_emit_load(c, val_temp, BE(c)->fp_reg, -sym->stack_offset);
                c->expr.is_float = 0;
                return val_temp;
            } else if (sym->type.size <= 16 &&
                       zc_sysv_record_units_ti(c, ast_node_get_typeinfo(c, node)).sse) {
                /* Sprint 706: FP-unit 9-16B compound literal is
                 * address-form (matching ast_expr_is_struct_addr). */
                int ptr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, ptr_temp, BE(c)->fp_reg, -sym->stack_offset);
                c->expr.is_float = 0;
                return ptr_temp;
            } else if (sym->type.size <= 16) {
                int val_temp = zc_alloc_temp(c);
                ir_emit_load(c, val_temp, BE(c)->fp_reg, -sym->stack_offset);
                /* Second chunk in the ABI secondary value register
                 * (VREG_2: rdx on x86-64, x1 on AArch64, a1 on RISC-V)
                 * — same convention as 9-16 byte struct returns and
                 * by-value argument marshaling. */
                ir_emit_load(c, VREG_2, BE(c)->fp_reg, -(sym->stack_offset - 8));
                c->expr.is_float = 0;
                return val_temp;
            } else {
                int ptr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, ptr_temp, BE(c)->fp_reg, -sym->stack_offset);
                c->expr.is_float = 0;
                return ptr_temp;
            }
        } else {
            int val_temp = zc_alloc_temp(c);
            if (sym->type.size == 1) {
                int addr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, addr_temp, TEMP_NONE, -sym->stack_offset);
                ir_emit_load_byte(c, val_temp, addr_temp);
            } else if (sym->type.size == 2) {
                int addr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, addr_temp, TEMP_NONE, -sym->stack_offset);
                ir_emit_load_16(c, val_temp, addr_temp);
            } else if (sym->type.size == 4) {
                int addr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, addr_temp, TEMP_NONE, -sym->stack_offset);
                ir_emit_load_32(c, val_temp, addr_temp);
            } else {
                ir_emit_load(c, val_temp, BE(c)->fp_reg, -sym->stack_offset);
            }
            c->expr.is_float = 0;
            return val_temp;
        }
}
