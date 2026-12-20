/* AST Lowering - Expression Lowering (AST to IR) */

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/expr_internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"

/* Lvalue address resolution & struct copy helpers -> lowering/lvalue.c */

/* Conservative AST probe (Sprint 40): does this expression evaluate to a
 * float/double under the double-width scalar FP model?  Used by the
 * ternary operator to pick the result temp's register class BEFORE the
 * then-arm move is emitted (the else arm's class is only known after it
 * is lowered, which happens after the then move).  Unrecognized shapes
 * return 0 (treat as int) - a wrong 0 keeps the pre-Sprint-40 behavior
 * (no regression) and never over-converts. */
int ast_expr_is_fp(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    if (ref == AST_NULL) return 0;
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    if (!n) return 0;
    switch (n->tag) {
        case NODE_FLOAT:
            return 1;
        case NODE_INT:
        case NODE_STRING:
        case NODE_BOOL:
        case NODE_NULLPTR:
        case NODE_VLA_SLOT:
            return 0;
        case NODE_CAST: {
            TypeInfo *ti = ast_node_get_typeinfo(c, n);
            return ti ? type_is_floating(ti) : 0;
        }
        case NODE_IDENT: {
            ZeroCCSym *s = zero_cc_find_local(c, n->s.str);
            if (s) return s->type.tag == TYPE_FLOAT || s->type.tag == TYPE_DOUBLE;
            ZeroCCGlobalVar *g = find_global_var(c, n->s.str);
            if (g) return g->type.tag == TYPE_FLOAT || g->type.tag == TYPE_DOUBLE;
            return 0;
        }
        case NODE_BINOP: {
            if (ast_expr_is_fp(c, arena, n->left)) return 1;
            switch (n->aux.op) {
                case TK_EQ: case TK_NE: case TK_LT: case TK_LE:
                case TK_GT: case TK_GE:
                    return 0;  /* comparisons yield int */
                default:
                    return ast_expr_is_fp(c, arena, n->right);
            }
        }
        case NODE_UNOP:
            switch (n->aux.op) {
                case TK_BANG:
                    return 0;  /* !x yields int even for FP x */
                default:
                    return ast_expr_is_fp(c, arena, n->left);
            }
        case NODE_TERNARY:
            return ast_expr_is_fp(c, arena, n->right) ||
                   ast_expr_is_fp(c, arena, n->aux.alt);
        case NODE_CALL: {
            ZeroCCASTNode *cal = zero_cc_ast_get(arena, n->left);
            if (cal && cal->tag == NODE_IDENT) {
                ZeroCCFunction *f = zero_cc_find_function(c, cal->s.str);
                if (f) return f->return_type.tag == TYPE_FLOAT ||
                            f->return_type.tag == TYPE_DOUBLE;
            }
            return 0;
        }
        default:
            return 0;
    }
}

bool zc_type_offset_is_float(const ZeroCCType *t, size_t off) {
    if (!t) return false;
    if (t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE) return true;
    if (t->tag == TYPE_USER_0 && zero_cc_type_is_vector(t)) {
        if (!t->base) return false;
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_offset_is_float(t->base, el_sz ? (off % el_sz) : 0);
    }
    if (t->tag == TYPE_ARRAY) {
        if (!t->base) return false;
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_offset_is_float(t->base, el_sz ? (off % el_sz) : 0);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (off >= m->offset && off < m->offset + m->size) {
                if (m->tag == TYPE_FLOAT || m->tag == TYPE_DOUBLE) return true;
                if (m->tag == TYPE_ARRAY && m->base) {
                    /* Sprint 531: recurse nested rows (`a[2][2]`). */
                    return zc_type_offset_is_float(m->base,
                        m->base->size ? ((off - m->offset) % m->base->size) : 0);
                }
                if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base) {
                    return zc_type_offset_is_float(m->base, off - m->offset);
                }
                return false;
            }
        }
        return false;
    }
    return false;
}

/* True when the scalar leaf at byte offset `off` of aggregate `t` is
 * __float128 (a 16-byte leaf under the quad model). */
bool zc_type_offset_is_float128(const ZeroCCCompiler *c, const ZeroCCType *t, size_t off) {
    if (!t) return false;
    if ((t->is_float128 || (zc_long_double_is_binary128(c) && t->is_long_double)) && t->size == 16) return true;
    if (t->tag == TYPE_ARRAY && t->base) {
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_offset_is_float128(c, t->base, el_sz ? (off % el_sz) : 0);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (off >= m->offset && off < m->offset + m->size) {
                if (m->is_float128 || (zc_long_double_is_binary128(c) && m->is_long_double)) return true;
                if (m->tag == TYPE_ARRAY && m->base) return zc_type_offset_is_float128(c, m->base, m->base->size ? ((off - m->offset) % m->base->size) : 0);
                if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base)
                    return zc_type_offset_is_float128(c, m->base, off - m->offset);
                return false;
            }
        }
    }
    return false;
}

/* True when the scalar leaf at byte offset `off` of aggregate `t` is
 * _Decimal128 (a 16-byte leaf, address-form like __float128). */
bool zc_type_offset_is_decimal128(const ZeroCCType *t, size_t off) {
    if (!t) return false;
    if (t->dec_width == 128) return true;
    if (t->tag == TYPE_ARRAY && t->base) {
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_offset_is_decimal128(t->base, el_sz ? (off % el_sz) : 0);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (off >= m->offset && off < m->offset + m->size) {
                if (m->dec_width == 128) return true;
                if (m->tag == TYPE_ARRAY && m->base) return zc_type_offset_is_decimal128(m->base, m->base->size ? ((off - m->offset) % m->base->size) : 0);
                if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base)
                    return zc_type_offset_is_decimal128(m->base, off - m->offset);
                return false;
            }
        }
    }
    return false;
}

/* Sprint 531: decimal width (32/64/128) of leaf at `off`, or 0.
 * Local brace init special-cased only _Decimal128; 32/64 leaves
 * stored via the FP path and lost the BID exponent field. */
int zc_type_offset_decimal_width(const ZeroCCType *t, size_t off) {
    if (!t) return 0;
    if (t->dec_width) return t->dec_width;
    if (t->tag == TYPE_ARRAY && t->base) {
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_offset_decimal_width(t->base, el_sz ? (off % el_sz) : 0);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (off >= m->offset && off < m->offset + m->size) {
                if (m->dec_width) return m->dec_width;
                if (m->tag == TYPE_ARRAY && m->base)
                    return zc_type_offset_decimal_width(m->base,
                        m->base->size ? ((off - m->offset) % m->base->size) : 0);
                if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base)
                    return zc_type_offset_decimal_width(m->base, off - m->offset);
                return 0;
            }
        }
    }
    return 0;
}

/* True when the scalar leaf at byte offset `off` of aggregate `t` is
 * __int128 / unsigned __int128 (a 16-byte integer leaf). */
bool zc_type_offset_is_int128(const ZeroCCType *t, size_t off) {
    if (!t) return false;
    if ((t->tag == TYPE_INT128 || t->tag == TYPE_UINT128) && t->size == 16) return true;
    if ((t->tag == TYPE_ARRAY || zero_cc_type_is_vector(t)) && t->base) {
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_offset_is_int128(t->base, el_sz ? (off % el_sz) : 0);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (off >= m->offset && off < m->offset + m->size) {
                if (m->tag == TYPE_INT128 || m->tag == TYPE_UINT128) return true;
                if (m->tag == TYPE_ARRAY && m->base) return zc_type_offset_is_int128(m->base, m->base->size ? ((off - m->offset) % m->base->size) : 0);
                if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base)
                    return zc_type_offset_is_int128(m->base, off - m->offset);
                return false;
            }
        }
    }
    return false;
}

/* True when the scalar leaf at byte offset `off` of aggregate `t` is _Float16. */
bool zc_type_offset_is_half(const ZeroCCType *t, size_t off) {
    if (!t) return false;
    if (t->is_half && t->size == 2) return true;
    if (t->tag == TYPE_ARRAY && t->base) {
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_offset_is_half(t->base, el_sz ? (off % el_sz) : 0);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (off >= m->offset && off < m->offset + m->size) {
                if (m->is_half) return true;
                if (m->tag == TYPE_ARRAY && m->base) return zc_type_offset_is_half(m->base, m->base->size ? ((off - m->offset) % m->base->size) : 0);
                if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base)
                    return zc_type_offset_is_half(m->base, off - m->offset);
                return false;
            }
        }
    }
    return false;
}

/* True when the scalar leaf at byte offset `off` of aggregate `t` is __bf16. */
bool zc_type_offset_is_bf16(const ZeroCCType *t, size_t off) {
    if (!t) return false;
    if (t->is_bf16 && t->size == 2) return true;
    if (t->tag == TYPE_ARRAY && t->base) {
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_offset_is_bf16(t->base, el_sz ? (off % el_sz) : 0);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (off >= m->offset && off < m->offset + m->size) {
                if (m->is_bf16) return true;
                if (m->tag == TYPE_ARRAY && m->base) return zc_type_offset_is_bf16(m->base, m->base->size ? ((off - m->offset) % m->base->size) : 0);
                if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base)
                    return zc_type_offset_is_bf16(m->base, off - m->offset);
                return false;
            }
        }
    }
    return false;
}

/* Convert an initializer value to the _Float16 bit pattern (GPR int). */
int zc_half_init_bits(ZeroCCCompiler *c, int val_temp) {
    if (!c->expr.is_float) {
        int f = zc_alloc_temp(c);
        ir_emit_cvtsi2sd(c, (uint32_t)f, (uint32_t)val_temp);
        val_temp = f;
    }
    int b = zc_alloc_temp(c);
    zc_emit_cvtd2h(c, (uint32_t)b, (uint32_t)val_temp);
    c->expr.is_float = 0;
    return b;
}

/* Convert an initializer value to the __bf16 bit pattern (GPR int). */
int zc_bf16_init_bits(ZeroCCCompiler *c, int val_temp) {
    if (!c->expr.is_float) {
        int f = zc_alloc_temp(c);
        ir_emit_cvtsi2sd(c, (uint32_t)f, (uint32_t)val_temp);
        val_temp = f;
    }
    int b = zc_alloc_temp(c);
    zc_emit_cvtd2bf(c, (uint32_t)b, (uint32_t)val_temp);
    c->expr.is_float = 0;
    return b;
}

/* ---------------------------------------------------------------------
 * _Float16 <-> double conversion emission (items 2/3).
 *
 * The IR ops (OP_CVTTSD2SI / OP_CVTSI2SD with imm == 1) are only emitted
 * where the backend implements them CORRECTLY:
 *   cvtd2h: AArch64 FCVT only. x86-64's F16C sequence converts through
 *     float (cvtsd2ss + vcvtps2ph), which double-rounds vs gcc; every
 *     other backend lacks the op entirely.
 *   cvth2d: x86-64 F16C and AArch64 FCVT (both exact).
 * Everywhere else the conversion is a call to the zero_rt soft-float
 * helpers __truncdfhf2 (single-rounding) / __extendhfdf2 (exact), the
 * same libcall names AND signatures gcc uses (the _Float16 value
 * travels in an FP register both ways). The call follows the __divdc3
 * marshalling pattern: the argument is spilled to a fresh frame slot
 * and recorded in the per-call FP-spill side table. One side-table
 * entry per OP_CALL, in emission order - see the note at
 * ir_note_helper_call.
 * ------------------------------------------------------------------- */

static void zc_register_half_helper(ZeroCCCompiler *c, const char *fn) {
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

/* Note a helper OP_CALL whose single argument is an FP value spilled
 * to `slot` (the __divdc3 side-table shape). */
static void zc_note_fp_arg_helper_call(ZeroCCCompiler *c, int32_t slot) {
    ir_emit_call_fpslot(c, (uint8_t)((slot >> 24) & 0xFF), slot & ZC_FPSLOT_OFF_MASK);
}

/* sNaN preservation at the _Float16 boundary, mirroring the float
 * vstoress/vloadss fixups (lowering/builtins/helpers.c): hardware
 * and soft conversions QUIET a signaling NaN, which would break
 * __builtin_issignaling round-trips through _Float16 objects
 * (c-torture execute/ieee/float16-builtin-issignaling-1). If the
 * source was a signaling NaN, clear the destination's quiet bit and
 * guarantee a nonzero payload. No-ops for every non-sNaN value. */
static int zc_half_bitflag_eq(ZeroCCCompiler *c, int bits, uint64_t mask, int shift, uint32_t cmp, int cc) {
    int sh = zc_alloc_temp(c);
    ir_emit_mov_imm(c, sh, shift);
    int t = zc_alloc_temp(c);
    ir_emit_shr(c, t, bits, sh);
    int m = zc_alloc_temp(c);
    ir_emit_mov_imm(c, m, (int64_t)mask);
    int m2 = zc_alloc_temp(c);
    ir_emit_and(c, m2, t, m);
    return zc_ovf_cmp_set_imm(c, m2, cmp, cc);
}

static void zc_cvtd2h_snan_fixup(ZeroCCCompiler *c, uint32_t dst, uint32_t src) {
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t slot = c->loc.stack_frame;
    ir_emit_fstore(c, src, TEMP_NONE, -slot);
    int dbits = zc_alloc_temp(c);
    ir_emit_load(c, dbits, BE(c)->fp_reg, -slot);
    int sn = zc_half_bitflag_eq(c, dbits, 0x7FF, 52, 0x7FF, CC_EQ);
    int m = zc_alloc_temp(c);
    ir_emit_mov_imm(c, m, (int64_t)0x000FFFFFFFFFFFFFULL);
    int t_man = zc_alloc_temp(c);
    ir_emit_and(c, t_man, dbits, m);
    sn = zc_ovf_and(c, sn, zc_ovf_cmp_set_imm(c, t_man, 0, CC_NE));
    sn = zc_ovf_and(c, sn, zc_half_bitflag_eq(c, dbits, 1, 51, 0, CC_EQ));
    int lab_skip = c->ir.next_label++;
    ir_emit_je(c, (uint32_t)sn, (uint16_t)lab_skip);
    int cl = zc_alloc_temp(c);
    ir_emit_mov_imm(c, cl, (int64_t)(int32_t)0xFFFFFDFF);   /* ~0x0200 */
    int t2 = zc_alloc_temp(c);
    ir_emit_and(c, t2, dst, cl);
    int one = zc_alloc_temp(c);
    ir_emit_mov_imm(c, one, 1);
    ir_emit_or(c, dst, t2, one);
    ir_emit_label(c, (uint32_t)lab_skip);
}

static void zc_cvth2d_snan_fixup(ZeroCCCompiler *c, uint32_t dst, uint32_t src) {
    int sn = zc_half_bitflag_eq(c, (int)src, 0x7C00, 0, 0x7C00, CC_EQ);
    int m = zc_alloc_temp(c);
    ir_emit_mov_imm(c, m, 0x03FF);
    int t_man = zc_alloc_temp(c);
    ir_emit_and(c, t_man, src, m);
    sn = zc_ovf_and(c, sn, zc_ovf_cmp_set_imm(c, t_man, 0, CC_NE));
    sn = zc_ovf_and(c, sn, zc_half_bitflag_eq(c, (int)src, 0x0200, 0, 0, CC_EQ));
    int lab_skip = c->ir.next_label++;
    ir_emit_je(c, (uint32_t)sn, (uint16_t)lab_skip);
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t slot = c->loc.stack_frame;
    ir_emit_fstore(c, dst, TEMP_NONE, -slot);
    int dbits = zc_alloc_temp(c);
    ir_emit_load(c, dbits, BE(c)->fp_reg, -slot);
    int cl = zc_alloc_temp(c);
    ir_emit_mov_imm(c, cl, (int64_t)0xFFF7FFFFFFFFFFFFLL);   /* ~(1ULL << 51) */
    int t2 = zc_alloc_temp(c);
    ir_emit_and(c, t2, dbits, cl);
    ir_emit_store(c, t2, BE(c)->fp_reg, -slot);
    ir_emit_fload(c, dst, TEMP_NONE, -slot);
    ir_emit_label(c, (uint32_t)lab_skip);
}

/* The AArch32 private helpers use double and an ordinary core word;
 * other targets keep the HFmode helper boundary. */
static void zc_call_binary16_helper(ZeroCCCompiler *c, const char *fn, uint32_t src,
                                    bool fp_arg, int32_t slot, uint8_t kind) {
    zc_register_half_helper(c, fn);
    ir_emit_call(c, fn);
    if (ir_get_count(c) > 0) {
        Instr *li = (Instr *)&ir_get_buffer(c)[ir_get_count(c) - 1];
        li->temp_dest = 1;
        li->temp_src1 = src;
        li->temp_src2 = TEMP_NONE;
        li->imm = 255;
        li->cond = fp_arg;
        li->width = 0;
        li->call_fp_regs = fp_arg;
    }
    if (fp_arg) zc_note_fp_arg_helper_call(c, slot | ((int)kind << 24));
}

void zc_emit_cvtd2h(ZeroCCCompiler *c, uint32_t dst, uint32_t src) {
    if (c->tgt.isa == ISA_AARCH64) {
        ir_emit_cvtd2h(c, dst, src);
        zc_cvtd2h_snan_fixup(c, dst, src);
        return;
    }
    bool a32 = c->tgt.isa == ISA_AARCH32;
    int32_t slot = c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    ir_emit_fstore(c, src, TEMP_NONE, -slot);
    zc_call_binary16_helper(c, a32 ? "zc_a32_trunc_f16_bits" : "__truncdfhf2",
                            src, true, slot, a32 ? ZC_FPSLOT_F64 : 0);
    if (a32) {
        ir_emit_mov_reg(c, dst, VREG_0);
        return;
    }
    /* The result is an HFmode value in the FP return register (libgcc
     * signature) - materialize the bits into an integer temp via a
     * memory round-trip, like a _Float16 call result. */
    int raddr = zc_alloc_temp(c);
    ir_emit_lea(c, (uint32_t)raddr, BE(c)->fp_reg, -slot);
    ir_emit_vstoresd(c, (uint32_t)raddr, (uint32_t)VREG_F0);
    ir_emit_load_16(c, dst, (uint32_t)raddr);
    zc_cvtd2h_snan_fixup(c, dst, src);
}

void zc_emit_cvth2d(ZeroCCCompiler *c, uint32_t dst, uint32_t src) {
    const ZeroCCISABackend *be = BE(c);
    if (be && (be->core.emit_fp_cvth2d || be->core.emit_fp_cvth2d_asm)) {
        ir_emit_cvth2d(c, dst, src);
        zc_cvth2d_snan_fixup(c, dst, src);
        c->expr.half_bits_temp = (int)src;
        c->expr.half_value_temp = (int)dst;
        return;
    }
    bool a32 = c->tgt.isa == ISA_AARCH32;
    int32_t slot = 0;
    if (!a32) {
        slot = c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
        ir_emit_store(c, src, BE(c)->fp_reg, -slot);
    }
    zc_call_binary16_helper(c, a32 ? "zc_a32_extend_f16_bits" : "__extendhfdf2", src, !a32, slot, 0);
    ir_emit_fmov(c, dst, VREG_F0);
    if (!a32) zc_cvth2d_snan_fixup(c, dst, src);
    c->expr.half_bits_temp = (int)src;
    c->expr.half_value_temp = (int)dst;
}

/* ---------------------------------------------------------------------
 * __bf16 <-> double conversion emission.
 *
 * double -> bf16: no backend implements a scalar op (hardware bf16
 * converts go through float and would double-round), so this calls
 * the zero_rt helper __truncdfbf2 (single-rounding, libgcc signature:
 * the BFmode value travels in an FP register), marshalled exactly
 * like the _Float16 helper path above.
 * bf16 -> double: exact, emitted as native IR in zc_emit_cvtbf2d.
 * ------------------------------------------------------------------- */

/* sNaN preservation at the __bf16 narrowing boundary, mirroring
 * zc_cvtd2h_snan_fixup: __truncdfbf2 quiets a signaling NaN (it sets
 * the bf16 quiet bit), which would break __builtin_issignaling
 * round-trips through __bf16 objects (c-torture
 * execute/ieee/bfloat16-builtin-issignaling-1). If the source was a
 * signaling NaN, clear the result's quiet bit (0x0040) and guarantee
 * a nonzero payload. No-op for every non-sNaN value. The widening
 * direction needs no fixup: it passes through the backend's float
 * load, whose own fixup preserves sNaNs. */
static void zc_cvtd2bf_snan_fixup(ZeroCCCompiler *c, uint32_t dst, uint32_t src) {
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t slot = c->loc.stack_frame;
    ir_emit_fstore(c, src, TEMP_NONE, -slot);
    int dbits = zc_alloc_temp(c);
    ir_emit_load(c, dbits, BE(c)->fp_reg, -slot);
    int sn = zc_half_bitflag_eq(c, dbits, 0x7FF, 52, 0x7FF, CC_EQ);
    int m = zc_alloc_temp(c);
    ir_emit_mov_imm(c, m, (int64_t)0x000FFFFFFFFFFFFFULL);
    int t_man = zc_alloc_temp(c);
    ir_emit_and(c, t_man, dbits, m);
    sn = zc_ovf_and(c, sn, zc_ovf_cmp_set_imm(c, t_man, 0, CC_NE));
    sn = zc_ovf_and(c, sn, zc_half_bitflag_eq(c, dbits, 1, 51, 0, CC_EQ));
    int lab_skip = c->ir.next_label++;
    ir_emit_je(c, (uint32_t)sn, (uint16_t)lab_skip);
    int cl = zc_alloc_temp(c);
    ir_emit_mov_imm(c, cl, (int64_t)(int32_t)0xFFFFFFBF);   /* ~0x0040 */
    int t2 = zc_alloc_temp(c);
    ir_emit_and(c, t2, dst, cl);
    int one = zc_alloc_temp(c);
    ir_emit_mov_imm(c, one, 1);
    ir_emit_or(c, dst, t2, one);
    ir_emit_label(c, (uint32_t)lab_skip);
}

void zc_emit_cvtd2bf(ZeroCCCompiler *c, uint32_t dst, uint32_t src) {
    zc_register_half_helper(c, "__truncdfbf2");
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t slot = c->loc.stack_frame;
    ir_emit_fstore(c, src, TEMP_NONE, -slot);
    ir_emit_call(c, "__truncdfbf2");
    if (ir_get_count(c) > 0) {
        Instr *li = (Instr *)&ir_get_buffer(c)[ir_get_count(c) - 1];
        li->temp_dest = 1;          /* one argument */
        li->temp_src1 = src;
        li->temp_src2 = TEMP_NONE;
        li->imm = 255;              /* arg0 travels via the spill slot */
        li->cond = 1;               /* arg0 is FP */
        li->width = 0;
        li->call_fp_regs = 1;          /* FP register-arg count (%al) */
    }
    zc_note_fp_arg_helper_call(c, slot);
    /* BFmode result in the FP return register: materialize the bits
     * into an integer temp via a memory round-trip. */
    int raddr = zc_alloc_temp(c);
    ir_emit_lea(c, (uint32_t)raddr, BE(c)->fp_reg, -slot);
    ir_emit_vstoresd(c, (uint32_t)raddr, (uint32_t)VREG_F0);
    ir_emit_load_16(c, dst, (uint32_t)raddr);
    zc_cvtd2bf_snan_fixup(c, dst, src);
}

void zc_emit_cvtbf2d(ZeroCCCompiler *c, uint32_t dst, uint32_t src) {
    /* bf16 -> double is exact and needs no helper (unlike the widening
     * call, a helper here would also recurse: __extendbfdf2's own body
     * widens its parameter through this very path). bfloat16 bits are
     * the top 16 bits of a float: shift them up, reinterpret as float,
     * and widen float -> double (exact). All generic IR ops, so this
     * works on every target. __extendbfdf2 stays in zero_rt for
     * external callers. */
    int m = zc_alloc_temp(c);
    ir_emit_mov_imm(c, m, 0xFFFF);
    int cl = zc_alloc_temp(c);
    ir_emit_and(c, cl, src, m);
    int sh = zc_alloc_temp(c);
    ir_emit_mov_imm(c, sh, 16);
    int fb = zc_alloc_temp(c);
    ir_emit_shl(c, fb, cl, sh);
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t slot = c->loc.stack_frame;
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, (uint32_t)addr, BE(c)->fp_reg, -slot);
    ir_emit_store_32(c, (uint32_t)fb, (uint32_t)addr);
    /* IR VLOADSS yields the double-model value directly (the backend
     * widens the loaded float) - no separate cvtss2sd, which would
     * re-read the double's low 32 bits as a float. */
    ir_emit_vloadss(c, dst, (uint32_t)addr);
    c->expr.half_bits_temp = (int)src;
    c->expr.half_value_temp = (int)dst;
}


/* ---------------------------------------------------------------------
 * __float128 quad model (x86-64): address-form 16-byte objects holding
 * true IEEE binary128 bits; every operation is a libgcc-convention
 * helper call into zero_rt's soft_quad. Marshalling follows gcc's
 * System V ABI: a __float128 value rides ONE XMM register (SSE+SSEUP),
 * so each quad argument is copied into a 16-byte frame slot and
 * recorded in the per-call FP-spill side table as a single
 * ZC_FPSLOT_V128 entry (the __m128 placement, one entry per OP_CALL,
 * in emission order), with a vload temp as the call-arg temp; a quad
 * result arrives whole in VREG_F0 and is materialized into a fresh
 * frame object with one 128-bit store.
 * ------------------------------------------------------------------- */

int zc_f128_new_obj(ZeroCCCompiler *c) {
    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
    c->loc.stack_frame += 16;
    int32_t off = c->loc.stack_frame;
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, (uint32_t)addr, BE(c)->fp_reg, -off);
    return addr;
}

int zc_f128_half(ZeroCCCompiler *c, int obj_addr, int hi) {
    if (!hi) {
        int lo = zc_alloc_temp(c);
        ir_emit_deref(c, lo, obj_addr);
        return lo;
    }
    int o8 = zc_alloc_temp(c);
    ir_emit_mov_imm(c, o8, 8);
    int a8 = zc_alloc_temp(c);
    ir_emit_add(c, a8, obj_addr, o8);
    int hv = zc_alloc_temp(c);
    ir_emit_deref(c, hv, a8);
    return hv;
}

/* Copy nq quad argument objects into fresh 16-byte frame slots (one
 * ZC_FPSLOT_V128 side-table entry each) and produce a vload arg temp
 * per argument. Fills args_out[]/slots_out[]. */
static void zc_f128_spill_quads(ZeroCCCompiler *c, const int *addrs, int nq,
                                int *args_out, int32_t *slots_out) {
    for (int h = 0; h < nq; h++) {
        c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
        c->loc.stack_frame += 16;
        int32_t slot = c->loc.stack_frame;
        for (int vw = 0; vw < 2; vw++) {
            int half = zc_f128_half(c, addrs[h], vw);
            ir_emit_store(c, (uint32_t)half, BE(c)->fp_reg, -(slot - 8 * vw));
        }
        slots_out[h] = slot | (ZC_FPSLOT_V128 << 24);
        args_out[h] = zc_alloc_temp(c);
        ir_emit_vload(c, (uint32_t)args_out[h], (uint32_t)addrs[h]);
    }
}

static void zc_f128_note_call(ZeroCCCompiler *c, const int32_t *slots, int nfp) {
    for (int h = 0; h < nfp && h < 16; h++) {
        ir_emit_call_fpslot(c, (uint8_t)((slots[h] >> 24) & 0xFF), slots[h] & ZC_FPSLOT_OFF_MASK);
    }
}

/* Patch the just-emitted OP_CALL (counted args already in place). */
static void zc_f128_patch_call(ZeroCCCompiler *c, int nargs, int arg0, int arg1,
                               int is_fp, int fp_count) {
    if (ir_get_count(c) == 0) return;
    Instr *ci = (Instr *)&ir_get_buffer(c)[ir_get_count(c) - 1];
    ci->temp_dest = (uint32_t)nargs;
    ci->temp_src1 = (uint32_t)arg0;
    ci->temp_src2 = (uint32_t)arg1;
    ci->imm = IR_CALL_ARG01_REG;
    ci->cond = is_fp ? 1 : 0;
    ci->width = is_fp ? 1 : 0;
    ci->call_fp_regs = (uint8_t)fp_count;
}

/* Materialize a quad call result (the whole value in VREG_F0) into a
 * fresh object; returns the object's address temp. */
static int zc_f128_collect_result(ZeroCCCompiler *c) {
    int obj = zc_f128_new_obj(c);
    ir_emit_vstore(c, (uint32_t)obj, (uint32_t)VREG_F0);
    return obj;
}

int zc_emit_f128_const(ZeroCCCompiler *c, uint64_t lo, uint64_t hi) {
    while (c->out.rodata_section.length % 16 != 0) zero_cc_emit_u8(&c->out.rodata_section, 0);
    size_t ro = c->out.rodata_section.length;
    zero_cc_buf_put_bytes(&c->out.rodata_section, &lo, sizeof(lo));
    zero_cc_buf_put_bytes(&c->out.rodata_section, &hi, sizeof(hi));
    int addr = zc_alloc_temp(c);
    ir_emit_lea_rip(c, (uint32_t)addr, ro);
    return addr;
}

int zc_emit_f128_copy(ZeroCCCompiler *c, int src_addr) {
    int obj = zc_f128_new_obj(c);
    int t = zc_alloc_temp(c);
    ir_emit_load128(c, t, src_addr);
    ir_emit_store128(c, t, obj);
    return obj;
}

int zc_emit_f128_binop(ZeroCCCompiler *c, const char *fn, int a_addr, int b_addr) {
    zc_register_half_helper(c, fn);
    int addrs[2] = { a_addr, b_addr };
    int args[2];
    int32_t slots[2];
    zc_f128_spill_quads(c, addrs, 2, args, slots);
    ir_emit_call(c, fn);
    zc_f128_patch_call(c, 2, args[0], args[1], 1, 2);
    zc_f128_note_call(c, slots, 2);
    return zc_f128_collect_result(c);
}

int zc_emit_f128_cmp_call(ZeroCCCompiler *c, const char *fn, int a_addr, int b_addr) {
    zc_register_half_helper(c, fn);
    int addrs[2] = { a_addr, b_addr };
    int args[2];
    int32_t slots[2];
    zc_f128_spill_quads(c, addrs, 2, args, slots);
    ir_emit_call(c, fn);
    zc_f128_patch_call(c, 2, args[0], args[1], 1, 2);
    zc_f128_note_call(c, slots, 2);
    int res = zc_alloc_temp(c);
    ir_emit_mov_reg(c, (uint32_t)res, VREG_0);
    ir_emit_sext(c, res, 4);
    return res;
}

/* Call a tf helper taking ONE quad argument; the result handling is
 * the caller's (result collect or scalar move). */
static void zc_f128_call_1q(ZeroCCCompiler *c, const char *fn, int addr) {
    zc_register_half_helper(c, fn);
    int args[1];
    int32_t slots[1];
    zc_f128_spill_quads(c, &addr, 1, args, slots);
    ir_emit_call(c, fn);
    zc_f128_patch_call(c, 1, args[0], TEMP_NONE, 1, 1);
    zc_f128_note_call(c, slots, 1);
}

int zc_emit_f128_to_double(ZeroCCCompiler *c, int addr) {
    zc_f128_call_1q(c, "__trunctfdf2", addr);
    int res = zc_alloc_temp(c);
    ir_emit_fmov(c, (uint32_t)res, (uint32_t)VREG_F0);
    return res;
}

int zc_emit_f128_to_float(ZeroCCCompiler *c, int addr) {
    zc_f128_call_1q(c, "__trunctfsf2", addr);
    /* The float result rides in the low 32 bits of VREG_F0 as a raw
     * ABI float pattern; capture it with the RAW store (vstoress
     * would reinterpret VREG_F0 as a model double and narrow that -
     * with a libgcc-convention helper the "double" is a subnormal
     * ~0), then reload as the model double (vloadss). */
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t slot = c->loc.stack_frame;
    int sa = zc_alloc_temp(c);
    ir_emit_lea(c, (uint32_t)sa, BE(c)->fp_reg, -slot);
    ir_emit_vstoress_raw(c, (uint32_t)sa, (uint32_t)VREG_F0);
    int res = zc_alloc_temp(c);
    ir_emit_vloadss(c, (uint32_t)res, (uint32_t)sa);
    return res;
}

int zc_emit_f128_to_int(ZeroCCCompiler *c, int addr, const TypeInfo *dst_ti) {
    size_t dsz = dst_ti ? type_size(dst_ti) : 8;
    bool uns = dst_ti && (dst_ti->modifiers & TYPE_MOD_UNSIGNED);
    return zc_emit_f128_to_int_sz(c, addr, dsz, uns);
}

int zc_emit_f128_to_int_sz(ZeroCCCompiler *c, int addr, size_t dsz, bool uns) {
    const char *fn = (dsz >= 8) ? (uns ? "__fixunstfdi" : "__fixtfdi")
                                : (uns ? "__fixunstfsi" : "__fixtfsi");
    zc_f128_call_1q(c, fn, addr);
    int res = zc_alloc_temp(c);
    ir_emit_mov_reg(c, (uint32_t)res, VREG_0);
    if (dsz < 8) {
        /* si-family results are 32-bit; extend to the temp's full width
         * the way the destination type reads it, then narrow for
         * 1/2-byte destinations. */
        if (uns) ir_emit_zext(c, (uint32_t)res, 4);
        else ir_emit_sext(c, (uint32_t)res, 4);
        if (dsz == 1 || dsz == 2) {
            if (uns) ir_emit_zext(c, (uint32_t)res, (int)dsz);
            else ir_emit_sext(c, (uint32_t)res, (int)dsz);
        }
    }
    return res;
}

int zc_emit_f128_to_bool(ZeroCCCompiler *c, int addr) {
    /* Exact without a call: nonzero iff any significand/exponent bit
     * is set (the sign bit alone is -0.0, which is false). */
    int lo = zc_f128_half(c, addr, 0);
    int hi = zc_f128_half(c, addr, 1);
    int m = zc_alloc_temp(c);
    ir_emit_mov_imm(c, m, (int64_t)0x7FFFFFFFFFFFFFFFULL);
    int hm = zc_alloc_temp(c);
    ir_emit_and(c, (uint32_t)hm, (uint32_t)hi, (uint32_t)m);
    int t = zc_alloc_temp(c);
    ir_emit_or(c, (uint32_t)t, (uint32_t)lo, (uint32_t)hm);
    int z = zc_alloc_temp(c);
    ir_emit_mov_imm(c, z, 0);
    int res = zc_alloc_temp(c);
    ir_emit_cmp(c, (uint32_t)t, (uint32_t)z);
    ir_emit_cond_set(c, (uint32_t)res, CC_NE);
    return res;
}

int zc_emit_f128_from_double(ZeroCCCompiler *c, int fp_temp) {
    zc_register_half_helper(c, "__extenddftf2");
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t slot = c->loc.stack_frame;
    ir_emit_fstore(c, (uint32_t)fp_temp, TEMP_NONE, -slot);
    int arg = zc_alloc_temp(c);
    ir_emit_fload(c, (uint32_t)arg, TEMP_NONE, -slot);
    ir_emit_call(c, "__extenddftf2");
    zc_f128_patch_call(c, 1, arg, TEMP_NONE, 1, 1);
    int32_t slots[1] = { slot };
    zc_f128_note_call(c, slots, 1);
    return zc_f128_collect_result(c);
}

int zc_emit_f128_from_float(ZeroCCCompiler *c, int fp_temp) {
    zc_register_half_helper(c, "__extendsftf2");
    /* The helper takes a float: the spill slot must hold the float bit
     * pattern in its low 4 bytes (high half zeroed). */
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t slot = c->loc.stack_frame;
    int z = zc_alloc_temp(c);
    ir_emit_mov_imm(c, z, 0);
    ir_emit_store(c, (uint32_t)z, BE(c)->fp_reg, -slot);
    int sa = zc_alloc_temp(c);
    ir_emit_lea(c, (uint32_t)sa, BE(c)->fp_reg, -slot);
    ir_emit_vstoress(c, (uint32_t)sa, (uint32_t)fp_temp);
    int arg = zc_alloc_temp(c);
    ir_emit_fload(c, (uint32_t)arg, TEMP_NONE, -slot);
    ir_emit_call(c, "__extendsftf2");
    zc_f128_patch_call(c, 1, arg, TEMP_NONE, 1, 1);
    int32_t slots[1] = { slot };
    zc_f128_note_call(c, slots, 1);
    return zc_f128_collect_result(c);
}

int zc_emit_f128_from_int(ZeroCCCompiler *c, int int_temp, const TypeInfo *src_ti) {
    size_t ssz = src_ti ? type_size(src_ti) : 8;
    bool uns = src_ti && (src_ti->modifiers & TYPE_MOD_UNSIGNED);
    const char *fn;
    int arg = int_temp;
    if (ssz >= 8) {
        fn = uns ? "__floatunditf" : "__floatditf";
    } else {
        fn = uns ? "__floatunsitf" : "__floatsitf";
        /* The helper reads a full 32-bit int; extend the value from
         * its true width first so stale high bits cannot leak in. */
        int ext = zc_alloc_temp(c);
        ir_emit_mov_reg(c, (uint32_t)ext, (uint32_t)int_temp);
        if (uns) ir_emit_zext(c, (uint32_t)ext, (int)ssz);
        else ir_emit_sext(c, (uint32_t)ext, (int)ssz);
        arg = ext;
    }
    zc_register_half_helper(c, fn);
    ir_emit_call(c, fn);
    zc_f128_patch_call(c, 1, arg, TEMP_NONE, 0, 0);

    return zc_f128_collect_result(c);
}

int zc_f128_convert_temp(ZeroCCCompiler *c, int t, const TypeInfo *ti) {
    if (zc_ti_is_quad(c, ti)) {
        c->expr.is_float = 0;
        return t;
    }
    if (c->expr.is_float) {
        int r = (ti && ti->kind == TYPE_KIND_FLOAT)
                    ? zc_emit_f128_from_float(c, t)
                    : zc_emit_f128_from_double(c, t);
        c->expr.is_float = 0;
        return r;
    }
    if (c->expr.is_128) {
        /* __int128 -> quad, composed exactly: hi * 2^64 + lo with the
         * signed high half and the unsigned low half. */
        int lo = zc_alloc_temp(c);
        ir_emit_lo128(c, (uint32_t)lo, (uint32_t)t);
        int hi = zc_alloc_temp(c);
        ir_emit_hi128(c, (uint32_t)hi, (uint32_t)t);
        TypeInfo s64 = {0}, u64 = {0};
        s64.kind = TYPE_KIND_LONG; u64.kind = TYPE_KIND_LONG;
        u64.modifiers = TYPE_MOD_UNSIGNED;
        int a = zc_emit_f128_from_int(c, hi, &s64);
        int scale = zc_emit_f128_const(c, 0, (uint64_t)0x403FULL << 48); /* 2^64 */
        a = zc_emit_f128_binop(c, "__multf3", a, scale);
        int b = zc_emit_f128_from_int(c, lo, &u64);
        int r = zc_emit_f128_binop(c, "__addtf3", a, b);
        c->expr.is_128 = 0;
        c->expr.is_float = 0;
        return r;
    }
    {
        int r = zc_emit_f128_from_int(c, t, ti);
        c->expr.is_float = 0;
        return r;
    }
}

/* Convert an address-form quad object to a NON-quad destination,
 * described by parts (kind is a TYPE_KIND_* value; the integer path
 * uses only dst_size/dst_unsigned). This is the implicit-conversion
 * counterpart of the explicit-cast dispatch in lowering/cast.c:
 * assignment, declaration initializers, returns and call arguments all
 * convert a quad source through here. Sets expr.is_float to the
 * result's form (1 for float/double/half/bf16 model values). */
int zc_f128_convert_from(ZeroCCCompiler *c, int addr, int dst_kind,
                         size_t dst_size, bool dst_unsigned,
                         bool dst_is_half, bool dst_is_bf16) {
    if (dst_is_half) {
        /* quad -> _Float16: through the exact double value, then the
         * single-rounding half conversion (mirrors the cast path). */
        int d = zc_emit_f128_to_double(c, addr);
        int hb = zc_alloc_temp(c);
        zc_emit_cvtd2h(c, (uint32_t)hb, (uint32_t)d);
        int hr = zc_alloc_temp(c);
        zc_emit_cvth2d(c, (uint32_t)hr, (uint32_t)hb);
        c->expr.is_float = 1;
        return hr;
    }
    if (dst_is_bf16) {
        int d = zc_emit_f128_to_double(c, addr);
        int hb = zc_alloc_temp(c);
        zc_emit_cvtd2bf(c, (uint32_t)hb, (uint32_t)d);
        int hr = zc_alloc_temp(c);
        zc_emit_cvtbf2d(c, (uint32_t)hr, (uint32_t)hb);
        c->expr.is_float = 1;
        return hr;
    }
    switch (dst_kind) {
        case TYPE_KIND_DOUBLE: {
            int r = zc_emit_f128_to_double(c, addr);
            c->expr.is_float = 1;
            return r;
        }
        case TYPE_KIND_FLOAT: {
            int r = zc_emit_f128_to_float(c, addr);
            c->expr.is_float = 1;
            return r;
        }
        case TYPE_KIND_BOOL: {
            int r = zc_emit_f128_to_bool(c, addr);
            c->expr.is_float = 0;
            return r;
        }
        case TYPE_KIND_VOID:
            c->expr.is_float = 0;
            return addr;
        default: {
            int r = zc_emit_f128_to_int_sz(c, addr, dst_size, dst_unsigned);
            c->expr.is_float = 0;
            return r;
        }
    }
}

int zc_f128_convert_from_zt(ZeroCCCompiler *c, int addr, const ZeroCCType *dst) {
    int kind = TYPE_KIND_LONG;
    if (dst) {
        if (dst->tag == TYPE_FLOAT) kind = TYPE_KIND_FLOAT;
        else if (dst->tag == TYPE_DOUBLE) kind = TYPE_KIND_DOUBLE;
        else if (dst->tag == TYPE_BOOL) kind = TYPE_KIND_BOOL;
        else if (dst->tag == TYPE_VOID) kind = TYPE_KIND_VOID;
    }
    return zc_f128_convert_from(c, addr, kind,
                                dst ? dst->size : 8,
                                dst ? zero_cc_type_is_unsigned(dst) : false,
                                dst ? dst->is_half : false,
                                dst ? dst->is_bf16 : false);
}

int zc_f128_convert_from_ti(ZeroCCCompiler *c, int addr, const TypeInfo *dst) {
    return zc_f128_convert_from(c, addr,
                                dst ? dst->kind : TYPE_KIND_LONG,
                                dst ? type_size(dst) : 8,
                                dst ? (dst->modifiers & TYPE_MOD_UNSIGNED) != 0 : false,
                                dst ? dst->is_half : false,
                                dst ? dst->is_bf16 : false);
}

int zc_f128_lower_value(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    int t = lower_expr(c, arena, ref);
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    TypeInfo *ti = n ? ast_node_get_typeinfo(c, n) : NULL;
    return zc_f128_convert_temp(c, t, ti);
}

/* ---------------------------------------------------------------------
 * C23 decimal floating point (x86-64): BID bit patterns carried as
 * values — _Decimal32 in an integer temp (zero-extended pattern),
 * _Decimal64 in an FP temp (raw bits; only bit-preserving moves ever
 * touch it), _Decimal128 as an address-form 16-byte object like
 * __float128. Every operation is a libgcc-convention __bid_* helper
 * call into zero_rt's soft_decimal (spill each argument to a frame
 * slot, one side-table entry per OP_CALL in emission order — the
 * f128 helper-call shape above). The binary-FP conversion helpers
 * (__bid_extenddfdd & family) are emitted here but implemented in
 * soft_decimal.c's conversion section.
 * ------------------------------------------------------------------- */

int zc_dec_width_ti(const TypeInfo *ti) {
    return ti ? ti->dec_width : 0;
}

int zc_dec_width_zt(const ZeroCCType *zt) {
    return zt ? zt->dec_width : 0;
}

static const char *zc_dec_sfx(int w) { return w == 32 ? "sd" : w == 128 ? "td" : "dd"; }

int zc_emit_dec_const(ZeroCCCompiler *c, int width, uint64_t lo, uint64_t hi) {
    if (width == 128) return zc_emit_f128_const(c, lo, hi);
    if (width == 32) {
        int t = zc_alloc_temp(c);
        ir_emit_mov_imm(c, (uint32_t)t, (int64_t)(uint32_t)lo);
        c->expr.is_float = 0;
        return t;
    }
    while (c->out.rodata_section.length % 8 != 0) zero_cc_emit_u8(&c->out.rodata_section, 0);
    size_t ro = c->out.rodata_section.length;
    zero_cc_buf_put_bytes(&c->out.rodata_section, &lo, sizeof(lo));
    int addr = zc_alloc_temp(c);
    ir_emit_lea_rip(c, (uint32_t)addr, ro);
    int t = zc_alloc_temp(c);
    ir_emit_vloadsd(c, (uint32_t)t, (uint32_t)addr);
    c->expr.is_float = 1;
    return t;
}

/* Allocate an ad-hoc frame slot for the decimal layer. The floor
 * is the callee-save reserve: in a frameless/promoted function the
 * shared loc.stack_frame counter starts at 0, and an ad-hoc
 * slot at offset 8 would land exactly on the first callee-saved
 * register's save slot (the backend saves rbx at fp-8) — a helper
 * spill there silently corrupts the caller's rbx. Regalloc spill
 * slots are based past the final counter value, so raising the
 * counter here cannot collide with them. */
static int32_t zc_dec_frame_slot(ZeroCCCompiler *c, int align, int size) {
    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
    c->loc.stack_frame = (c->loc.stack_frame + (align - 1)) & ~(align - 1);
    c->loc.stack_frame += size;
    return c->loc.stack_frame;
}

/* Spill one decimal value temp into a fresh frame slot and return the
 * side-table entry; *arg_out receives the call-arg temp. */
static int32_t zc_dec_spill1(ZeroCCCompiler *c, int width, int temp, int *arg_out) {
    if (width == 128) {
        int32_t slot;
        zc_f128_spill_quads(c, &temp, 1, arg_out, &slot);
        return slot;
    }
    *arg_out = temp;
    int32_t slot = zc_dec_frame_slot(c, 8, 8);
    if (width == 32) {
        ir_emit_store(c, (uint32_t)temp, BE(c)->fp_reg, -slot);
        /* The call-arg temp must be an FP temp: the call preamble
         * moves FP arg temps register-to-register, and an integer
         * temp's bits would never reach the XMM register (the D64
         * path's args are genuine FP temps). Reload the pattern from
         * the slot as a raw 8-byte FP value (pattern in the low 32,
         * zeros above — the slot held the zero-extended pattern). */
        int sa = zc_alloc_temp(c);
        ir_emit_lea(c, (uint32_t)sa, BE(c)->fp_reg, -slot);
        int ft = zc_alloc_temp(c);
        ir_emit_vloadsd(c, (uint32_t)ft, (uint32_t)sa);
        *arg_out = ft;
    } else {
        ir_emit_fstore(c, (uint32_t)temp, TEMP_NONE, -slot);
    }
    return slot;
}

/* Collect a decimal helper result (in VREG_F0) into value form. */
static int zc_dec_collect(ZeroCCCompiler *c, int width) {
    if (width == 128) return zc_f128_collect_result(c);
    if (width == 32) {
        int32_t slot = zc_dec_frame_slot(c, 8, 8);
        int sa = zc_alloc_temp(c);
        ir_emit_lea(c, (uint32_t)sa, BE(c)->fp_reg, -slot);
        ir_emit_vstoresd(c, (uint32_t)sa, (uint32_t)VREG_F0);
        int res = zc_alloc_temp(c);
        ir_emit_load_32(c, (uint32_t)res, (uint32_t)sa);
        c->expr.is_float = 0;
        return res;
    }
    int res = zc_alloc_temp(c);
    ir_emit_fmov(c, (uint32_t)res, (uint32_t)VREG_F0);
    c->expr.is_float = 1;
    return res;
}

int zc_emit_dec_binop(ZeroCCCompiler *c, int width, const char *op, int a, int b) {
    char fn[24];
    snprintf(fn, sizeof(fn), "__bid_%s%s3", op, zc_dec_sfx(width));
    /* ir_emit_call stores the name pointer: intern it (the f128 layer
     * passes literals; a stack buffer would dangle). */
    const char *ifn = zero_cc_intern_string(c, fn);
    zc_register_half_helper(c, ifn);
    int args[2];
    int32_t slots[2];
    slots[0] = zc_dec_spill1(c, width, a, &args[0]);
    slots[1] = zc_dec_spill1(c, width, b, &args[1]);
    ir_emit_call(c, ifn);
    zc_f128_patch_call(c, 2, args[0], args[1], 1, 2);
    zc_f128_note_call(c, slots, 2);
    return zc_dec_collect(c, width);
}

int zc_emit_dec_cmp_call(ZeroCCCompiler *c, int width, const char *op, int a, int b) {
    char fn[24];
    snprintf(fn, sizeof(fn), "__bid_%s%s2", op, zc_dec_sfx(width));
    const char *ifn = zero_cc_intern_string(c, fn);
    zc_register_half_helper(c, ifn);
    int args[2];
    int32_t slots[2];
    slots[0] = zc_dec_spill1(c, width, a, &args[0]);
    slots[1] = zc_dec_spill1(c, width, b, &args[1]);
    ir_emit_call(c, ifn);
    zc_f128_patch_call(c, 2, args[0], args[1], 1, 2);
    zc_f128_note_call(c, slots, 2);
    int res = zc_alloc_temp(c);
    ir_emit_mov_reg(c, (uint32_t)res, VREG_0);
    /* The __bid_*2 helpers return a C int: only eax is guaranteed, so
     * sign-extend from 32 bits before the 64-bit sign/zero tests the
     * comparison dispatch performs (a host-compiled helper in JIT
     * mode leaves the high half of rax unspecified). */
    ir_emit_sext(c, (uint32_t)res, 4);
    c->expr.is_float = 0;
    return res;
}

/* Call a __bid helper taking ONE decimal argument (width aw) and
 * returning a decimal value of width rw. */
static int zc_dec_call_1d(ZeroCCCompiler *c, const char *fn, int aw, int a, int rw) {
    fn = zero_cc_intern_string(c, fn);
    zc_register_half_helper(c, fn);
    int arg;
    int32_t slot = zc_dec_spill1(c, aw, a, &arg);
    ir_emit_call(c, fn);
    zc_f128_patch_call(c, 1, arg, TEMP_NONE, 1, 1);
    int32_t slots[1] = { slot };
    zc_f128_note_call(c, slots, 1);
    return zc_dec_collect(c, rw);
}

/* Decimal width -> decimal width conversion helper name. */
static const char *zc_dec_width_fn(int sw, int dw, char *buf, size_t bufsz) {
    snprintf(buf, bufsz, "__bid_%s%s%s2",
             dw > sw ? "extend" : "trunc", zc_dec_sfx(sw), zc_dec_sfx(dw));
    return buf;
}

int zc_emit_dec_to_bool(ZeroCCCompiler *c, int t, int width) {
    /* A decimal value is zero iff its form is A (combination field
     * top bits != 11) and its coefficient is 0; form B (which includes
     * Inf and NaN) always has a nonzero coefficient. */
    if (width == 128) {
        int lo = zc_f128_half(c, t, 0);
        int hi = zc_f128_half(c, t, 1);
        int formb = zc_half_bitflag_eq(c, hi, 3, 61, 3, CC_EQ);
        int m = zc_alloc_temp(c);
        ir_emit_mov_imm(c, (uint32_t)m, (int64_t)((1ULL << 49) - 1));
        int ch = zc_alloc_temp(c);
        ir_emit_and(c, (uint32_t)ch, (uint32_t)hi, (uint32_t)m);
        int any = zc_alloc_temp(c);
        ir_emit_or(c, (uint32_t)any, (uint32_t)ch, (uint32_t)lo);
        int nz = zc_ovf_cmp_set_imm(c, any, 0, CC_NE);
        int res = zc_alloc_temp(c);
        ir_emit_or(c, (uint32_t)res, (uint32_t)formb, (uint32_t)nz);
        c->expr.is_float = 0;
        return res;
    }
    int bits = t;
    if (width == 64) {
        c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
        c->loc.stack_frame += 8;
        int32_t slot = c->loc.stack_frame;
        ir_emit_fstore(c, (uint32_t)t, TEMP_NONE, -slot);
        bits = zc_alloc_temp(c);
        ir_emit_load(c, (uint32_t)bits, BE(c)->fp_reg, -slot);
    }
    int formb = (width == 32)
        ? zc_half_bitflag_eq(c, bits, 3, 29, 3, CC_EQ)
        : zc_half_bitflag_eq(c, bits, 3, 61, 3, CC_EQ);
    int m = zc_alloc_temp(c);
    ir_emit_mov_imm(c, (uint32_t)m,
                    width == 32 ? (int64_t)((1ULL << 23) - 1)
                                : (int64_t)((1ULL << 53) - 1));
    int coef = zc_alloc_temp(c);
    ir_emit_and(c, (uint32_t)coef, (uint32_t)bits, (uint32_t)m);
    int nz = zc_ovf_cmp_set_imm(c, coef, 0, CC_NE);
    int res = zc_alloc_temp(c);
    ir_emit_or(c, (uint32_t)res, (uint32_t)formb, (uint32_t)nz);
    c->expr.is_float = 0;
    return res;
}

static int zc_emit_dec_from_int(ZeroCCCompiler *c, int int_temp,
                                const TypeInfo *src_ti, int width) {
    size_t ssz = src_ti ? type_size(src_ti) : 8;
    bool uns = src_ti && (src_ti->modifiers & TYPE_MOD_UNSIGNED);
    char fn[28];
    int arg = int_temp;
    if (ssz >= 8) {
        snprintf(fn, sizeof(fn), "__bid_float%sdi%s", uns ? "uns" : "",
                 zc_dec_sfx(width));
    } else {
        /* The si helpers read a full 32-bit int; extend first so stale
         * high bits cannot leak in (mirrors zc_emit_f128_from_int). */
        int ext = zc_alloc_temp(c);
        ir_emit_mov_reg(c, (uint32_t)ext, (uint32_t)int_temp);
        if (uns) ir_emit_zext(c, (uint32_t)ext, (int)ssz);
        else ir_emit_sext(c, (uint32_t)ext, (int)ssz);
        arg = ext;
        snprintf(fn, sizeof(fn), "__bid_float%ssi%s", uns ? "uns" : "",
                 zc_dec_sfx(width));
    }
    const char *ifn = zero_cc_intern_string(c, fn);
    zc_register_half_helper(c, ifn);
    ir_emit_call(c, ifn);
    zc_f128_patch_call(c, 1, arg, TEMP_NONE, 0, 0);

    return zc_dec_collect(c, width);
}

static int zc_emit_dec_to_int_sz(ZeroCCCompiler *c, int t, int width,
                                 size_t dsz, bool uns) {
    char fn[28];
    snprintf(fn, sizeof(fn), "__bid_fix%s%s%s", uns ? "uns" : "",
             zc_dec_sfx(width), dsz >= 8 ? "di" : "si");
    const char *ifn = zero_cc_intern_string(c, fn);
    zc_register_half_helper(c, ifn);
    int arg;
    int32_t slot = zc_dec_spill1(c, width, t, &arg);
    ir_emit_call(c, ifn);
    zc_f128_patch_call(c, 1, arg, TEMP_NONE, 1, 1);
    int32_t slots[1] = { slot };
    zc_f128_note_call(c, slots, 1);
    int res = zc_alloc_temp(c);
    ir_emit_mov_reg(c, (uint32_t)res, VREG_0);
    if (dsz < 8) {
        if (uns) ir_emit_zext(c, (uint32_t)res, 4);
        else ir_emit_sext(c, (uint32_t)res, 4);
        if (dsz == 1 || dsz == 2) {
            if (uns) ir_emit_zext(c, (uint32_t)res, (int)dsz);
            else ir_emit_sext(c, (uint32_t)res, (int)dsz);
        }
    }
    c->expr.is_float = 0;
    return res;
}

/* Decimal -> double (exact helper) as a model-double FP temp. */
static int zc_emit_dec_to_double(ZeroCCCompiler *c, int t, int width) {
    char fn[28];
    if (width == 32) snprintf(fn, sizeof(fn), "__bid_extendsddf");
    else snprintf(fn, sizeof(fn), "__bid_trunc%sdf", zc_dec_sfx(width));
    int r = zc_dec_call_1d(c, fn, width, t, 64);
    /* The helper returns a true double in VREG_F0; zc_dec_collect for
     * width 64 already moved it into an FP temp. */
    (void)r;
    c->expr.is_float = 1;
    return r;
}

/* Decimal -> float as a model-double FP temp (the codebase's float
 * value form), via the raw ABI-float capture (see f128_to_float). */
static int zc_emit_dec_to_float(ZeroCCCompiler *c, int t, int width) {
    char fn[28];
    snprintf(fn, sizeof(fn), "__bid_trunc%ssf", zc_dec_sfx(width));
    const char *ifn = zero_cc_intern_string(c, fn);
    zc_register_half_helper(c, ifn);
    int arg;
    int32_t slot = zc_dec_spill1(c, width, t, &arg);
    ir_emit_call(c, ifn);
    zc_f128_patch_call(c, 1, arg, TEMP_NONE, 1, 1);
    int32_t slots[1] = { slot };
    zc_f128_note_call(c, slots, 1);
    int32_t rslot = zc_dec_frame_slot(c, 8, 8);
    int sa = zc_alloc_temp(c);
    ir_emit_lea(c, (uint32_t)sa, BE(c)->fp_reg, -rslot);
    ir_emit_vstoress_raw(c, (uint32_t)sa, (uint32_t)VREG_F0);
    int res = zc_alloc_temp(c);
    ir_emit_vloadss(c, (uint32_t)res, (uint32_t)sa);
    c->expr.is_float = 1;
    return res;
}

/* Binary FP (model double in an FP temp; is_float_kind distinguishes
 * a float source, whose ABI form is the narrowed 32-bit pattern) ->
 * decimal. */
static int zc_emit_dec_from_binary(ZeroCCCompiler *c, int t, bool is_float_kind,
                                   int width) {
    char fn[28];
    /* libgcc naming: binary->decimal is the extend family except
     * double->_Decimal32, which is __bid_truncdfsd. */
    snprintf(fn, sizeof(fn), "__bid_%s%s%s",
             (is_float_kind || width != 32) ? "extend" : "trunc",
             is_float_kind ? "sf" : "df", zc_dec_sfx(width));
    const char *ifn = zero_cc_intern_string(c, fn);
    zc_register_half_helper(c, ifn);
    int32_t slot = zc_dec_frame_slot(c, 8, 8);
    if (is_float_kind) {
        int sa = zc_alloc_temp(c);
        ir_emit_lea(c, (uint32_t)sa, BE(c)->fp_reg, -slot);
        ir_emit_vstoress(c, (uint32_t)sa, (uint32_t)t);
    } else {
        ir_emit_fstore(c, (uint32_t)t, TEMP_NONE, -slot);
    }
    ir_emit_call(c, ifn);
    zc_f128_patch_call(c, 1, t, TEMP_NONE, 1, 1);
    int32_t slots[1] = { slot };
    zc_f128_note_call(c, slots, 1);
    return zc_dec_collect(c, width);
}

int zc_dec_from_value(ZeroCCCompiler *c, int t, const TypeInfo *src_ti, int width) {
    int sw = zc_dec_width_ti(src_ti);
    if (sw) {
        if (sw == width) {
            c->expr.is_float = (width == 64);
            return t;
        }
        char buf[28];
        return zc_dec_call_1d(c, zc_dec_width_fn(sw, width, buf, sizeof buf),
                              sw, t, width);
    }
    if (src_ti && zc_ti_is_quad(c, src_ti)) {
        /* Via the exact double value (a correctly-rounded quad ->
         * decimal conversion composes through double here; the direct
         * path is a follow-up). */
        int d = zc_emit_f128_to_double(c, t);
        return zc_emit_dec_from_binary(c, d, false, width);
    }
    if (c->expr.is_float) {
        bool isfk = src_ti && (src_ti->kind == TYPE_KIND_FLOAT ||
                               src_ti->is_half || src_ti->is_bf16);
        /* half/bf16 arrive as model doubles (their widening already
         * happened), so they take the df entry; only a true float
         * source narrows to the sf ABI form. */
        if (src_ti && (src_ti->is_half || src_ti->is_bf16)) isfk = false;
        return zc_emit_dec_from_binary(c, t, isfk, width);
    }
    if (c->expr.is_128) {
        /* __int128 -> decimal, composed in _Decimal128 arithmetic
         * (hi * 2^64 + lo, signed high half, unsigned low half; the
         * 2^64 constant is exact at 34 digits), then narrowed to the
         * target width. Within a rounding of the exact conversion. */
        int lo = zc_alloc_temp(c);
        ir_emit_lo128(c, (uint32_t)lo, (uint32_t)t);
        int hi = zc_alloc_temp(c);
        ir_emit_hi128(c, (uint32_t)hi, (uint32_t)t);
        TypeInfo s64 = {0}, u64 = {0};
        s64.kind = TYPE_KIND_LONG; u64.kind = TYPE_KIND_LONG;
        u64.modifiers = TYPE_MOD_UNSIGNED;
        int a = zc_emit_dec_from_int(c, hi, &s64, 128);
        /* 2^64 as a BID128 pattern: coef 2^64 (form A, exp 0). */
        int scale = zc_emit_dec_const(c, 128, 0, (6176ULL << 49) | 1);
        a = zc_emit_dec_binop(c, 128, "mul", a, scale);
        int b = zc_emit_dec_from_int(c, lo, &u64, 128);
        int r = zc_emit_dec_binop(c, 128, "add", a, b);
        c->expr.is_128 = 0;
        if (width == 128) { c->expr.is_float = 0; return r; }
        char buf[28];
        return zc_dec_call_1d(c, zc_dec_width_fn(128, width, buf, sizeof buf),
                              128, r, width);
    }
    return zc_emit_dec_from_int(c, t, src_ti, width);
}

int zc_dec_to_value_ti(ZeroCCCompiler *c, int t, int width, const TypeInfo *dst_ti) {
    if (!dst_ti) { c->expr.is_float = 0; return t; }
    int dw = zc_dec_width_ti(dst_ti);
    if (dw) {
        if (dw == width) { c->expr.is_float = (width == 64); return t; }
        char buf[28];
        return zc_dec_call_1d(c, zc_dec_width_fn(width, dw, buf, sizeof buf),
                              width, t, dw);
    }
    if (zc_ti_is_quad(c, dst_ti)) {
        int d = zc_emit_dec_to_double(c, t, width);
        int r = zc_emit_f128_from_double(c, d);
        c->expr.is_float = 0;
        return r;
    }
    if (dst_ti->is_half) {
        int d = zc_emit_dec_to_double(c, t, width);
        int hb = zc_alloc_temp(c);
        zc_emit_cvtd2h(c, (uint32_t)hb, (uint32_t)d);
        int hr = zc_alloc_temp(c);
        zc_emit_cvth2d(c, (uint32_t)hr, (uint32_t)hb);
        c->expr.is_float = 1;
        return hr;
    }
    if (dst_ti->is_bf16) {
        int d = zc_emit_dec_to_double(c, t, width);
        int hb = zc_alloc_temp(c);
        zc_emit_cvtd2bf(c, (uint32_t)hb, (uint32_t)d);
        int hr = zc_alloc_temp(c);
        zc_emit_cvtbf2d(c, (uint32_t)hr, (uint32_t)hb);
        c->expr.is_float = 1;
        return hr;
    }
    switch (dst_ti->kind) {
        case TYPE_KIND_DOUBLE: {
            int r = zc_emit_dec_to_double(c, t, width);
            c->expr.is_float = 1;
            return r;
        }
        case TYPE_KIND_FLOAT: {
            int r = zc_emit_dec_to_float(c, t, width);
            c->expr.is_float = 1;
            return r;
        }
        case TYPE_KIND_BOOL: {
            int r = zc_emit_dec_to_bool(c, t, width);
            c->expr.is_float = 0;
            return r;
        }
        case TYPE_KIND_VOID:
            c->expr.is_float = 0;
            return t;
        default: {
            int r = zc_emit_dec_to_int_sz(c, t, width, type_size(dst_ti),
                                          (dst_ti->modifiers & TYPE_MOD_UNSIGNED) != 0);
            c->expr.is_float = 0;
            return r;
        }
    }
}

int zc_dec_to_value_zt(ZeroCCCompiler *c, int t, int width, const ZeroCCType *dst_zt) {
    if (!dst_zt) { c->expr.is_float = 0; return t; }
    int dw = zc_dec_width_zt(dst_zt);
    if (dw) {
        if (dw == width) { c->expr.is_float = (width == 64); return t; }
        char buf[28];
        return zc_dec_call_1d(c, zc_dec_width_fn(width, dw, buf, sizeof buf),
                              width, t, dw);
    }
    if (zc_zt_is_quad(c, dst_zt)) {
        int d = zc_emit_dec_to_double(c, t, width);
        int r = zc_emit_f128_from_double(c, d);
        c->expr.is_float = 0;
        return r;
    }
    if (dst_zt->is_half) {
        int d = zc_emit_dec_to_double(c, t, width);
        int hb = zc_alloc_temp(c);
        zc_emit_cvtd2h(c, (uint32_t)hb, (uint32_t)d);
        int hr = zc_alloc_temp(c);
        zc_emit_cvth2d(c, (uint32_t)hr, (uint32_t)hb);
        c->expr.is_float = 1;
        return hr;
    }
    if (dst_zt->is_bf16) {
        int d = zc_emit_dec_to_double(c, t, width);
        int hb = zc_alloc_temp(c);
        zc_emit_cvtd2bf(c, (uint32_t)hb, (uint32_t)d);
        int hr = zc_alloc_temp(c);
        zc_emit_cvtbf2d(c, (uint32_t)hr, (uint32_t)hb);
        c->expr.is_float = 1;
        return hr;
    }
    int kind = TYPE_KIND_LONG;
    if (dst_zt->tag == TYPE_FLOAT) kind = TYPE_KIND_FLOAT;
    else if (dst_zt->tag == TYPE_DOUBLE) kind = TYPE_KIND_DOUBLE;
    else if (dst_zt->tag == TYPE_BOOL) kind = TYPE_KIND_BOOL;
    else if (dst_zt->tag == TYPE_VOID) kind = TYPE_KIND_VOID;
    switch (kind) {
        case TYPE_KIND_DOUBLE: {
            int r = zc_emit_dec_to_double(c, t, width);
            c->expr.is_float = 1;
            return r;
        }
        case TYPE_KIND_FLOAT: {
            int r = zc_emit_dec_to_float(c, t, width);
            c->expr.is_float = 1;
            return r;
        }
        case TYPE_KIND_BOOL: {
            int r = zc_emit_dec_to_bool(c, t, width);
            c->expr.is_float = 0;
            return r;
        }
        case TYPE_KIND_VOID:
            c->expr.is_float = 0;
            return t;
        default: {
            int r = zc_emit_dec_to_int_sz(c, t, width, dst_zt->size,
                                          zero_cc_type_is_unsigned(dst_zt));
            c->expr.is_float = 0;
            return r;
        }
    }
}

int zc_dec_lower_value(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, int width) {
    int t = lower_expr(c, arena, ref);
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    TypeInfo *ti = n ? ast_node_get_typeinfo(c, n) : NULL;
    return zc_dec_from_value(c, t, ti, width);
}

static int lower_expr_body(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);

/* Sprint 118 (type-system hardening #1, slice 1): per-temp type tags.
 *
 * The value every expression produces is stamped with the semantic type of
 * its AST node (the frontend's verdict, independent of the lowering's own
 * UAC/width analysis). The tags let the width marks, OP_OVF_TRAP metadata,
 * the expr.is_float/expr.is_128 flags, and the FP/128-bit op
 * choices become CHECKABLE invariants (tools/type_tag_verifier.py + the
 * flag check below) instead of conventions enforced by memory. Slice 1:
 * emission + checks only - no codegen consumes the tags yet.
 */

/* Map a byte width to the tag width code (ZC_TAGW_*); -1 if not a
 * supported byte width (complex/vector elements are 1/2/4/8/16 bytes). */
static int zc_width_code_from_bytes(int bytes) {
    switch (bytes) {
        case 1:  return ZC_TAGW_1;
        case 2:  return ZC_TAGW_2;
        case 4:  return ZC_TAGW_4;
        case 8:  return ZC_TAGW_8;
        case 16: return ZC_TAGW_16;
        default: return -1;
    }
}

/* Map the semantic TypeInfo to a temp tag. Address-form rvalues (complex,
 * vectors, structs, decaying arrays) and pointers are address tags; complex
 * and vector additionally carry the ELEMENT size the frontend resolved
 * (Sprint 120, slice 3 - they were plain ZC_TAG_PTR, so the verifier could
 * not check the Sprint 115l complex-esz / 113 vector-lane bug class). Structs/
 * unions that are *values* are not stamped (no claim) since the IR materializes
 * them through VREG_0/VREG_2 or sret buffers, not a plain value temp. */
static inline uint8_t zc_tag_from_typeinfo(ZeroCCCompiler *c, const TypeInfo *ti) {
    if (!ti) return ZC_TAG_NONE;
    bool uns = (ti->modifiers & TYPE_MOD_UNSIGNED) != 0;
    switch (ti->kind) {
        case TYPE_KIND_BOOL:   return ZC_TAG_INT(ZC_TAGW_1);
        case TYPE_KIND_CHAR:   return uns ? ZC_TAG_UINT(ZC_TAGW_1) : ZC_TAG_INT(ZC_TAGW_1);
        case TYPE_KIND_SHORT:  if (ti->is_half || ti->is_bf16) return ZC_TAG_FLOAT(ZC_TAGW_8); /* rvalue is in the double model */
                               return uns ? ZC_TAG_UINT(ZC_TAGW_2) : ZC_TAG_INT(ZC_TAGW_2);
        case TYPE_KIND_INT:    return uns ? ZC_TAG_UINT(ZC_TAGW_4) : ZC_TAG_INT(ZC_TAGW_4);
        case TYPE_KIND_LONG:   return uns ? ZC_TAG_UINT(ZC_TAGW_8) : ZC_TAG_INT(ZC_TAGW_8);
        case TYPE_KIND_INT128: return uns ? ZC_TAG_UINT128 : ZC_TAG_INT128;
        case TYPE_KIND_FLOAT:
            /* A _Decimal32 rvalue is a BID pattern in an integer temp. */
            if (ti->is_decimal && c && zc_dec_active(c)) return ZC_TAG_UINT(ZC_TAGW_4);
            return ZC_TAG_FLOAT(ZC_TAGW_4);
        case TYPE_KIND_DOUBLE:
            /* Under the quad model a __float128 rvalue is address-form
             * (a pointer to the 16-byte object), not an FP temp. */
            if (zc_ti_is_quad(c, ti)) return ZC_TAG_PTR;
            /* A _Decimal128 rvalue is likewise address-form. */
            if (ti->is_decimal && ti->dec_width == 128 && c && zc_dec_active(c)) return ZC_TAG_PTR;
            return ZC_TAG_FLOAT(ti->is_float128 || ti->is_long_double
                                                   ? ZC_TAGW_16 : ZC_TAGW_8);
        case TYPE_KIND_ENUM:   return uns ? ZC_TAG_UINT(ZC_TAGW_4) : ZC_TAG_INT(ZC_TAGW_4);
        case TYPE_KIND_POINTER:
        case TYPE_KIND_FUNCTION:
        case TYPE_KIND_ARRAY:
            return ZC_TAG_PTR;
        case TYPE_KIND_COMPLEX:
        case TYPE_KIND_VECTOR: {
            /* Address-form aggregate: carry the element size so the tag
             * records the element width the frontend resolved (the esz
             * side channel becomes a checkable invariant). A missing /
             * unresolvable element falls back to the plain address tag
             * (no element claim). */
            const TypeInfo *el = ti->details.array.base;
            int wc = el ? zc_width_code_from_bytes((int)type_size(el)) : -1;
            if (wc < 0) return ZC_TAG_PTR;
            return (ti->kind == TYPE_KIND_COMPLEX)
                   ? ZC_TAG_COMPLEX((uint8_t)wc)
                   : ZC_TAG_VECTOR((uint8_t)wc);
        }
        case TYPE_KIND_STRUCT:
        case TYPE_KIND_UNION:
            return ZC_TAG_NONE;  /* value-form struct: no claim (slice 1) */
        default:
            return ZC_TAG_NONE;
    }
}

/* Flag/tag agreement check at every expression boundary: the producer-side
 * invariant that the side-channel flags match the semantic type of the temp
 * just produced. Mismatches are the "consumer must remember the producer's
 * type" bug class - slice 1 reports them, slice 2 makes the tags the source
 * of truth. Never fatal (no behavior change); the hard gate is
 * tools/type_tag_verifier.py. */
static void zc_temp_tag_check_flags(ZeroCCCompiler *c, uint32_t t) {
    uint8_t cls = zc_tag_class(zc_temp_tag(c, t));
    bool bad = c->expr.is_float
               ? cls != ZC_TAGCLS_FLOAT
               : c->expr.is_128
                 ? !(cls == ZC_TAGCLS_INT128 || cls == ZC_TAGCLS_UINT128)
                 : (cls == ZC_TAGCLS_FLOAT || cls == ZC_TAGCLS_INT128 ||
                    cls == ZC_TAGCLS_UINT128);
    if (!bad) return;
    size_t n = ++c->ir.type_tag_mismatches;
    /* Report at 1st, 10th, 100th, ... mismatch (log-rate-limited). */
    size_t p = 1;
    while (p < n) p *= 10;
    if (p == n) {
        const ZeroCCFunction *fn = zero_cc_get_current_fn(c);
        const char *tu = c->lex.source_filename;
        fprintf(stderr,
            "type-tag check: %zu flag/type mismatches so far "
            "(temp r%u: class=%u float=%d t128=%d) [tu=%s function=%s]\n",
            n, (unsigned)t, (unsigned)cls, (int)c->expr.is_float,
            (int)c->expr.is_128, tu && *tu ? tu : "<unknown>",
            fn && fn->name[0] ? fn->name : "<unknown>");
    }
}

int lower_expr(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    if (ref == AST_NULL) return TEMP_NONE;
    int t = lower_expr_body(c, arena, ref);
    if (t != (int)TEMP_NONE && zc_temp_is_user((uint32_t)t)) {
        ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
        /* _Float16 rvalues: a half-typed node that was lowered through the
         * integer (storage) path holds binary16 bits - widen to the double
         * value model. A half-typed node already in the float model (arith,
         * cast) is rounded back to half precision. */
        {
            TypeInfo *hti = ast_node_get_typeinfo(c, node);
            if (hti && hti->is_half && hti->kind == TYPE_KIND_SHORT) {
                if (!c->expr.is_float) {
                    int d = zc_alloc_temp(c);
                    zc_emit_cvth2d(c, (uint32_t)d, (uint32_t)t);
                    t = d;
                } else {
                    int h = zc_alloc_temp(c);
                    zc_emit_cvtd2h(c, (uint32_t)h, (uint32_t)t);
                    int d = zc_alloc_temp(c);
                    zc_emit_cvth2d(c, (uint32_t)d, (uint32_t)h);
                    t = d;
                }
                c->expr.is_float = 1;
            }
            /* __bf16 rvalues: same two shapes as _Float16 above (storage
             * bits widened, or a float-model value rounded back). */
            if (hti && hti->is_bf16 && hti->kind == TYPE_KIND_SHORT) {
                if (!c->expr.is_float) {
                    int d = zc_alloc_temp(c);
                    zc_emit_cvtbf2d(c, (uint32_t)d, (uint32_t)t);
                    t = d;
                } else {
                    int h = zc_alloc_temp(c);
                    zc_emit_cvtd2bf(c, (uint32_t)h, (uint32_t)t);
                    int d = zc_alloc_temp(c);
                    zc_emit_cvtbf2d(c, (uint32_t)d, (uint32_t)h);
                    t = d;
                }
                c->expr.is_float = 1;
            }
        }
        /* Stamp only untagged temps: a ternary/comma returns a branch temp
         * already stamped by the inner call with the branch's type (the
         * value that is actually in the temp). */
        if (zc_temp_tag(c, (uint32_t)t) == ZC_TAG_NONE) {
            zc_temp_tag_set(c, (uint32_t)t,
                            zc_tag_from_typeinfo(c, ast_node_get_typeinfo(c, node)));
        }
        zc_temp_tag_check_flags(c, (uint32_t)t);
    }
    return t;
}

static int lower_expr_body(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    if (ref == AST_NULL) return TEMP_NONE;
    ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
    if (!node) return TEMP_NONE;
    if (node->line > 0) {
        c->lex.current_line = node->line;
        c->lex.current_col = (uint16_t)node->col;
    }
    c->expr.is_128 = 0;  /* GNU __int128 (Sprint 109): 128-bit cases set it */
    c->expr.is_64 = 0;   /* Sprint 170 (rv32 i64): 64-bit cases set it */
    c->expr.cx_valid = 0;     /* Complex (Sprint 227): complex cases set it */

    switch (node->tag) {
        case NODE_INT:
            return zc_lower_expr_int(c, arena, ref, node);
        case NODE_CLEANUP_ADDR: {
            size_t slot = (size_t)node->int_val;
            c->expr.is_float = 0;
            return slot < c->loc.count ? zc_sym_addr(c, &c->loc.syms[slot], 0) : TEMP_NONE;
        }
        case NODE_VLA_SLOT:
            return zc_lower_expr_vla_slot(c, arena, ref, node);

        case NODE_VLA_DIM_SLOT:
            return zc_lower_expr_vla_dim_slot(c, arena, ref, node);
        case NODE_BOOL:
            return zc_lower_expr_bool(c, arena, ref, node);

        case NODE_NULLPTR:
            return zc_lower_expr_nullptr(c, arena, ref, node);
        case NODE_FLOAT:
            return zc_lower_expr_float(c, arena, ref, node);

        case NODE_STRING:
            return zc_lower_expr_string(c, arena, ref, node);

        case NODE_IDENT:
            return zc_lower_expr_ident(c, arena, ref, node);

        case NODE_BINOP:
            return lower_expr_binop(c, arena, node);

        case NODE_COMMA:
            lower_expr(c, arena, node->left);
            return lower_expr(c, arena, node->right);

        case NODE_LABEL_ADDR:
            return zc_lower_expr_label_addr(c, arena, ref, node);

        case NODE_UNOP:
            return lower_expr_unop(c, arena, node);

        case NODE_CAST:
            return lower_expr_cast(c, arena, node);

        case NODE_VA_START:
            return lower_expr_va_start(c, arena, node);

        case NODE_VA_ARG:
            return lower_expr_va_arg(c, arena, node);

        case NODE_ASSIGN:
            return lower_expr_assign(c, arena, node);

        case NODE_TERNARY:
            return zc_lower_expr_ternary(c, arena, ref, node);

        case NODE_COMPOUND_LIT:
            return zc_lower_expr_compound_lit(c, arena, ref, node);

        case NODE_STMT_EXPR:
            return zc_lower_expr_stmt_expr(c, arena, ref, node);

        case NODE_INDEX:
            return zc_lower_expr_index(c, arena, ref, node);

        case NODE_MEMBER:
            return zc_lower_expr_member(c, arena, ref, node);

        case NODE_CALL:
            return lower_expr_call(c, arena, node);

        default:
            return TEMP_NONE;

    }
}

ZcExprVal lower_expr_val(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    c->expr.half_bits_temp = TEMP_NONE;
    c->expr.half_value_temp = TEMP_NONE;
    c->expr.cx_valid = 0;
    int t = lower_expr(c, arena, ref);
    ZcExprVal v = {
        .temp = t,
        .is_float = (uint8_t)c->expr.is_float,
        .is_128 = (uint8_t)c->expr.is_128,
        .is_64 = (uint8_t)c->expr.is_64,
        .cx_valid = (uint8_t)c->expr.cx_valid,
        .cx_rr = c->expr.cx_rr,
        .cx_ri = c->expr.cx_ri,
        .cx_esz = c->expr.cx_esz,
        .half_bits_temp = c->expr.half_bits_temp,
        .half_value_temp = c->expr.half_value_temp
    };
    c->expr.cx_valid = 0;
    return v;
}

