/* AST Lowering - Expression Lowering (AST to IR) */

#include "zero_cc/ir/ast_lowering_internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/core/lto.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"

/* Lvalue address resolution & struct copy helpers -> ast_lowering_lvalue.c */

/* Conservative AST probe (Sprint 40): does this expression evaluate to a
 * float/double under the double-width scalar FP model?  Used by the
 * ternary operator to pick the result temp's register class BEFORE the
 * then-arm move is emitted (the else arm's class is only known after it
 * is lowered, which happens after the then move).  Unrecognized shapes
 * return 0 (treat as int) - a wrong 0 keeps the pre-Sprint-40 behavior
 * (no regression) and never over-converts. */
static int ast_expr_is_fp(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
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

static bool zc_type_offset_is_float(const ZeroCCType *t, size_t off) {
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
                if (m->tag == TYPE_ARRAY && m->base &&
                    (m->base->tag == TYPE_FLOAT || m->base->tag == TYPE_DOUBLE)) return true;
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
static bool zc_type_offset_is_float128(const ZeroCCType *t, size_t off) {
    if (!t) return false;
    if (t->is_float128 && t->size == 16) return true;
    if (t->tag == TYPE_ARRAY && t->base) {
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_offset_is_float128(t->base, el_sz ? (off % el_sz) : 0);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (off >= m->offset && off < m->offset + m->size) {
                if (m->is_float128) return true;
                if (m->tag == TYPE_ARRAY && m->base) return zc_type_offset_is_float128(m->base, m->base->size ? ((off - m->offset) % m->base->size) : 0);
                if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base)
                    return zc_type_offset_is_float128(m->base, off - m->offset);
                return false;
            }
        }
    }
    return false;
}

/* True when the scalar leaf at byte offset `off` of aggregate `t` is
 * _Decimal128 (a 16-byte leaf, address-form like __float128). */
static bool zc_type_offset_is_decimal128(const ZeroCCType *t, size_t off) {
    if (!t) return false;
    if (t->is_decimal && t->size == 16) return true;
    if (t->tag == TYPE_ARRAY && t->base) {
        size_t el_sz = t->base->size ? t->base->size : 4;
        return zc_type_offset_is_decimal128(t->base, el_sz ? (off % el_sz) : 0);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (off >= m->offset && off < m->offset + m->size) {
                if (m->is_decimal && m->size == 16) return true;
                if (m->tag == TYPE_ARRAY && m->base) return zc_type_offset_is_decimal128(m->base, m->base->size ? ((off - m->offset) % m->base->size) : 0);
                if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base)
                    return zc_type_offset_is_decimal128(m->base, off - m->offset);
                return false;
            }
        }
    }
    return false;
}

/* True when the scalar leaf at byte offset `off` of aggregate `t` is
 * __int128 / unsigned __int128 (a 16-byte integer leaf). */
static bool zc_type_offset_is_int128(const ZeroCCType *t, size_t off) {
    if (!t) return false;
    if ((t->tag == TYPE_INT128 || t->tag == TYPE_UINT128) && t->size == 16) return true;
    if (t->tag == TYPE_ARRAY && t->base) {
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
static bool zc_type_offset_is_half(const ZeroCCType *t, size_t off) {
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
static bool zc_type_offset_is_bf16(const ZeroCCType *t, size_t off) {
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
static int zc_half_init_bits(ZeroCCCompiler *c, int val_temp) {
    if (!c->last_expr_is_float) {
        int f = zc_alloc_temp(c);
        ir_emit_cvtsi2sd(c, (uint32_t)f, (uint32_t)val_temp);
        val_temp = f;
    }
    int b = zc_alloc_temp(c);
    zc_emit_cvtd2h(c, (uint32_t)b, (uint32_t)val_temp);
    c->last_expr_is_float = 0;
    return b;
}

/* Convert an initializer value to the __bf16 bit pattern (GPR int). */
static int zc_bf16_init_bits(ZeroCCCompiler *c, int val_temp) {
    if (!c->last_expr_is_float) {
        int f = zc_alloc_temp(c);
        ir_emit_cvtsi2sd(c, (uint32_t)f, (uint32_t)val_temp);
        val_temp = f;
    }
    int b = zc_alloc_temp(c);
    zc_emit_cvtd2bf(c, (uint32_t)b, (uint32_t)val_temp);
    c->last_expr_is_float = 0;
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
    if (c->function_count < ZERO_CC_MAX_FUNCTIONS &&
        !zero_cc_find_function(c, fn)) {
        ZeroCCFunction *zfn = &c->functions[c->function_count++];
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
    IREmitterContext *ctx = &c->lowering.ir_ctx;
    if (ctx->call_count >= ZC_MAX_TRACKED_CALLS) return;
    int cidx = ctx->call_count++;
    memset(ctx->call_fp_spills[cidx], 0, sizeof ctx->call_fp_spills[cidx]);
    ctx->call_fp_spills[cidx][0] = slot;
    ctx->call_fp_spill_counts[cidx] = 1;
    ctx->call_range_counts[cidx] = 0;
    ctx->call_range_offs[cidx] = 0;
    ctx->call_range_pos[cidx] = 0;
}

/* sNaN preservation at the _Float16 boundary, mirroring the float
 * vstoress/vloadss fixups (ast_lowering_builtin_helpers.c): hardware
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
    c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
    c->current_stack_frame += 8;
    int32_t slot = c->current_stack_frame;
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
    int lab_skip = c->ir_next_label++;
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
    int lab_skip = c->ir_next_label++;
    ir_emit_je(c, (uint32_t)sn, (uint16_t)lab_skip);
    c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
    c->current_stack_frame += 8;
    int32_t slot = c->current_stack_frame;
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

void zc_emit_cvtd2h(ZeroCCCompiler *c, uint32_t dst, uint32_t src) {
    if (c->isa == ISA_AARCH64) {
        ir_emit_cvtd2h(c, dst, src);
        zc_cvtd2h_snan_fixup(c, dst, src);
        return;
    }
    zc_register_half_helper(c, "__truncdfhf2");
    c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
    c->current_stack_frame += 8;
    int32_t slot = c->current_stack_frame;
    ir_emit_fstore(c, src, TEMP_NONE, -slot);
    ir_emit_call(c, "__truncdfhf2");
    if (ir_get_count(c) > 0) {
        Instr *li = (Instr *)&ir_get_buffer(c)[ir_get_count(c) - 1];
        li->temp_dest = 1;          /* one argument */
        li->temp_src1 = src;
        li->temp_src2 = TEMP_NONE;
        li->imm = 255;              /* arg0 travels via the spill slot */
        li->cond = 1;               /* arg0 is FP */
        li->width = 0;
        li->label_idx = 1;          /* FP register-arg count (%al) */
    }
    zc_note_fp_arg_helper_call(c, slot);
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
        c->last_half_bits_temp = (int)src;
        c->last_half_value_temp = (int)dst;
        return;
    }
    /* __extendhfdf2 takes an HFmode argument (libgcc signature): the
     * binary16 bits travel in an FP register, so spill them into an FP
     * argument slot exactly like a _Float16 call argument. */
    zc_register_half_helper(c, "__extendhfdf2");
    c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
    c->current_stack_frame += 8;
    int32_t slot = c->current_stack_frame;
    ir_emit_store(c, src, BE(c)->fp_reg, -slot);
    ir_emit_call(c, "__extendhfdf2");
    if (ir_get_count(c) > 0) {
        Instr *li = (Instr *)&ir_get_buffer(c)[ir_get_count(c) - 1];
        li->temp_dest = 1;          /* one argument */
        li->temp_src1 = src;
        li->temp_src2 = TEMP_NONE;
        li->imm = 255;              /* arg0 travels via the spill slot */
        li->cond = 1;               /* arg0 is FP */
        li->width = 0;
        li->label_idx = 1;          /* FP register-arg count (%al) */
    }
    zc_note_fp_arg_helper_call(c, slot);
    ir_emit_fmov(c, dst, VREG_F0);
    zc_cvth2d_snan_fixup(c, dst, src);
    c->last_half_bits_temp = (int)src;
    c->last_half_value_temp = (int)dst;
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
    c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
    c->current_stack_frame += 8;
    int32_t slot = c->current_stack_frame;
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
    int lab_skip = c->ir_next_label++;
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
    c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
    c->current_stack_frame += 8;
    int32_t slot = c->current_stack_frame;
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
        li->label_idx = 1;          /* FP register-arg count (%al) */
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
    c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
    c->current_stack_frame += 8;
    int32_t slot = c->current_stack_frame;
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, (uint32_t)addr, BE(c)->fp_reg, -slot);
    ir_emit_store_32(c, (uint32_t)fb, (uint32_t)addr);
    /* IR VLOADSS yields the double-model value directly (the backend
     * widens the loaded float) - no separate cvtss2sd, which would
     * re-read the double's low 32 bits as a float. */
    ir_emit_vloadss(c, dst, (uint32_t)addr);
    c->last_half_bits_temp = (int)src;
    c->last_half_value_temp = (int)dst;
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

static int zc_f128_new_obj(ZeroCCCompiler *c) {
    c->current_stack_frame = (c->current_stack_frame + 15) & ~15;
    c->current_stack_frame += 16;
    int32_t off = c->current_stack_frame;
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
        c->current_stack_frame = (c->current_stack_frame + 15) & ~15;
        c->current_stack_frame += 16;
        int32_t slot = c->current_stack_frame;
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
    IREmitterContext *ctx = &c->lowering.ir_ctx;
    if (ctx->call_count >= ZC_MAX_TRACKED_CALLS) return;
    int cidx = ctx->call_count++;
    memset(ctx->call_fp_spills[cidx], 0, sizeof ctx->call_fp_spills[cidx]);
    for (int h = 0; h < nfp && h < 16; h++) ctx->call_fp_spills[cidx][h] = slots[h];
    ctx->call_fp_spill_counts[cidx] = nfp;
    ctx->call_range_counts[cidx] = 0;
    ctx->call_range_offs[cidx] = 0;
    ctx->call_range_pos[cidx] = 0;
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
    ci->label_idx = (uint16_t)fp_count;
}

/* Materialize a quad call result (the whole value in VREG_F0) into a
 * fresh object; returns the object's address temp. */
static int zc_f128_collect_result(ZeroCCCompiler *c) {
    int obj = zc_f128_new_obj(c);
    ir_emit_vstore(c, (uint32_t)obj, (uint32_t)VREG_F0);
    return obj;
}

int zc_emit_f128_const(ZeroCCCompiler *c, uint64_t lo, uint64_t hi) {
    while (c->rodata_section.length % 16 != 0) zero_cc_emit_u8(&c->rodata_section, 0);
    size_t ro = c->rodata_section.length;
    zero_cc_buf_put_bytes(&c->rodata_section, &lo, sizeof(lo));
    zero_cc_buf_put_bytes(&c->rodata_section, &hi, sizeof(hi));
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
    c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
    c->current_stack_frame += 8;
    int32_t slot = c->current_stack_frame;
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
    c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
    c->current_stack_frame += 8;
    int32_t slot = c->current_stack_frame;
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
    c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
    c->current_stack_frame += 8;
    int32_t slot = c->current_stack_frame;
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
    ir_note_helper_call(c);
    return zc_f128_collect_result(c);
}

int zc_f128_convert_temp(ZeroCCCompiler *c, int t, const TypeInfo *ti) {
    if (ti && ti->is_float128) {
        c->last_expr_is_float = 0;
        return t;
    }
    if (c->last_expr_is_float) {
        int r = (ti && ti->kind == TYPE_KIND_FLOAT)
                    ? zc_emit_f128_from_float(c, t)
                    : zc_emit_f128_from_double(c, t);
        c->last_expr_is_float = 0;
        return r;
    }
    if (c->last_expr_is_128) {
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
        c->last_expr_is_128 = 0;
        c->last_expr_is_float = 0;
        return r;
    }
    {
        int r = zc_emit_f128_from_int(c, t, ti);
        c->last_expr_is_float = 0;
        return r;
    }
}

/* Convert an address-form quad object to a NON-quad destination,
 * described by parts (kind is a TYPE_KIND_* value; the integer path
 * uses only dst_size/dst_unsigned). This is the implicit-conversion
 * counterpart of the explicit-cast dispatch in ast_lowering_cast.c:
 * assignment, declaration initializers, returns and call arguments all
 * convert a quad source through here. Sets last_expr_is_float to the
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
        c->last_expr_is_float = 1;
        return hr;
    }
    if (dst_is_bf16) {
        int d = zc_emit_f128_to_double(c, addr);
        int hb = zc_alloc_temp(c);
        zc_emit_cvtd2bf(c, (uint32_t)hb, (uint32_t)d);
        int hr = zc_alloc_temp(c);
        zc_emit_cvtbf2d(c, (uint32_t)hr, (uint32_t)hb);
        c->last_expr_is_float = 1;
        return hr;
    }
    switch (dst_kind) {
        case TYPE_KIND_DOUBLE: {
            int r = zc_emit_f128_to_double(c, addr);
            c->last_expr_is_float = 1;
            return r;
        }
        case TYPE_KIND_FLOAT: {
            int r = zc_emit_f128_to_float(c, addr);
            c->last_expr_is_float = 1;
            return r;
        }
        case TYPE_KIND_BOOL: {
            int r = zc_emit_f128_to_bool(c, addr);
            c->last_expr_is_float = 0;
            return r;
        }
        case TYPE_KIND_VOID:
            c->last_expr_is_float = 0;
            return addr;
        default: {
            int r = zc_emit_f128_to_int_sz(c, addr, dst_size, dst_unsigned);
            c->last_expr_is_float = 0;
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
    return (ti && ti->is_decimal) ? (int)ti->dec_width : 0;
}

int zc_dec_width_zt(const ZeroCCType *zt) {
    if (!zt || !zt->is_decimal) return 0;
    return zt->size == 16 ? 128 : zt->size == 8 ? 64 : 32;
}

static const char *zc_dec_sfx(int w) { return w == 32 ? "sd" : w == 128 ? "td" : "dd"; }

int zc_emit_dec_const(ZeroCCCompiler *c, int width, uint64_t lo, uint64_t hi) {
    if (width == 128) return zc_emit_f128_const(c, lo, hi);
    if (width == 32) {
        int t = zc_alloc_temp(c);
        ir_emit_mov_imm(c, (uint32_t)t, (int64_t)(uint32_t)lo);
        c->last_expr_is_float = 0;
        return t;
    }
    while (c->rodata_section.length % 8 != 0) zero_cc_emit_u8(&c->rodata_section, 0);
    size_t ro = c->rodata_section.length;
    zero_cc_buf_put_bytes(&c->rodata_section, &lo, sizeof(lo));
    int addr = zc_alloc_temp(c);
    ir_emit_lea_rip(c, (uint32_t)addr, ro);
    int t = zc_alloc_temp(c);
    ir_emit_vloadsd(c, (uint32_t)t, (uint32_t)addr);
    c->last_expr_is_float = 1;
    return t;
}

/* Allocate an ad-hoc frame slot for the decimal layer. The floor
 * is the callee-save reserve: in a frameless/promoted function the
 * shared current_stack_frame counter starts at 0, and an ad-hoc
 * slot at offset 8 would land exactly on the first callee-saved
 * register's save slot (the backend saves rbx at fp-8) — a helper
 * spill there silently corrupts the caller's rbx. Regalloc spill
 * slots are based past the final counter value, so raising the
 * counter here cannot collide with them. */
static int32_t zc_dec_frame_slot(ZeroCCCompiler *c, int align, int size) {
    if (c->current_stack_frame < BE(c)->callee_save_frame_reserve)
        c->current_stack_frame = BE(c)->callee_save_frame_reserve;
    c->current_stack_frame = (c->current_stack_frame + (align - 1)) & ~(align - 1);
    c->current_stack_frame += size;
    return c->current_stack_frame;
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
        c->last_expr_is_float = 0;
        return res;
    }
    int res = zc_alloc_temp(c);
    ir_emit_fmov(c, (uint32_t)res, (uint32_t)VREG_F0);
    c->last_expr_is_float = 1;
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
    c->last_expr_is_float = 0;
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
        c->last_expr_is_float = 0;
        return res;
    }
    int bits = t;
    if (width == 64) {
        c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
        c->current_stack_frame += 8;
        int32_t slot = c->current_stack_frame;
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
    c->last_expr_is_float = 0;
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
    ir_note_helper_call(c);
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
    c->last_expr_is_float = 0;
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
    c->last_expr_is_float = 1;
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
    c->last_expr_is_float = 1;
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
            c->last_expr_is_float = (width == 64);
            return t;
        }
        char buf[28];
        return zc_dec_call_1d(c, zc_dec_width_fn(sw, width, buf, sizeof buf),
                              sw, t, width);
    }
    if (src_ti && src_ti->is_float128 && zc_f128_active(c)) {
        /* Via the exact double value (a correctly-rounded quad ->
         * decimal conversion composes through double here; the direct
         * path is a follow-up). */
        int d = zc_emit_f128_to_double(c, t);
        return zc_emit_dec_from_binary(c, d, false, width);
    }
    if (c->last_expr_is_float) {
        bool isfk = src_ti && (src_ti->kind == TYPE_KIND_FLOAT ||
                               src_ti->is_half || src_ti->is_bf16);
        /* half/bf16 arrive as model doubles (their widening already
         * happened), so they take the df entry; only a true float
         * source narrows to the sf ABI form. */
        if (src_ti && (src_ti->is_half || src_ti->is_bf16)) isfk = false;
        return zc_emit_dec_from_binary(c, t, isfk, width);
    }
    if (c->last_expr_is_128) {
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
        c->last_expr_is_128 = 0;
        if (width == 128) { c->last_expr_is_float = 0; return r; }
        char buf[28];
        return zc_dec_call_1d(c, zc_dec_width_fn(128, width, buf, sizeof buf),
                              128, r, width);
    }
    return zc_emit_dec_from_int(c, t, src_ti, width);
}

int zc_dec_to_value_ti(ZeroCCCompiler *c, int t, int width, const TypeInfo *dst_ti) {
    if (!dst_ti) { c->last_expr_is_float = 0; return t; }
    int dw = zc_dec_width_ti(dst_ti);
    if (dw) {
        if (dw == width) { c->last_expr_is_float = (width == 64); return t; }
        char buf[28];
        return zc_dec_call_1d(c, zc_dec_width_fn(width, dw, buf, sizeof buf),
                              width, t, dw);
    }
    if (dst_ti->is_float128 && zc_f128_active(c)) {
        int d = zc_emit_dec_to_double(c, t, width);
        int r = zc_emit_f128_from_double(c, d);
        c->last_expr_is_float = 0;
        return r;
    }
    if (dst_ti->is_half) {
        int d = zc_emit_dec_to_double(c, t, width);
        int hb = zc_alloc_temp(c);
        zc_emit_cvtd2h(c, (uint32_t)hb, (uint32_t)d);
        int hr = zc_alloc_temp(c);
        zc_emit_cvth2d(c, (uint32_t)hr, (uint32_t)hb);
        c->last_expr_is_float = 1;
        return hr;
    }
    if (dst_ti->is_bf16) {
        int d = zc_emit_dec_to_double(c, t, width);
        int hb = zc_alloc_temp(c);
        zc_emit_cvtd2bf(c, (uint32_t)hb, (uint32_t)d);
        int hr = zc_alloc_temp(c);
        zc_emit_cvtbf2d(c, (uint32_t)hr, (uint32_t)hb);
        c->last_expr_is_float = 1;
        return hr;
    }
    switch (dst_ti->kind) {
        case TYPE_KIND_DOUBLE: {
            int r = zc_emit_dec_to_double(c, t, width);
            c->last_expr_is_float = 1;
            return r;
        }
        case TYPE_KIND_FLOAT: {
            int r = zc_emit_dec_to_float(c, t, width);
            c->last_expr_is_float = 1;
            return r;
        }
        case TYPE_KIND_BOOL: {
            int r = zc_emit_dec_to_bool(c, t, width);
            c->last_expr_is_float = 0;
            return r;
        }
        case TYPE_KIND_VOID:
            c->last_expr_is_float = 0;
            return t;
        default: {
            int r = zc_emit_dec_to_int_sz(c, t, width, type_size(dst_ti),
                                          (dst_ti->modifiers & TYPE_MOD_UNSIGNED) != 0);
            c->last_expr_is_float = 0;
            return r;
        }
    }
}

int zc_dec_to_value_zt(ZeroCCCompiler *c, int t, int width, const ZeroCCType *dst_zt) {
    if (!dst_zt) { c->last_expr_is_float = 0; return t; }
    int dw = zc_dec_width_zt(dst_zt);
    if (dw) {
        if (dw == width) { c->last_expr_is_float = (width == 64); return t; }
        char buf[28];
        return zc_dec_call_1d(c, zc_dec_width_fn(width, dw, buf, sizeof buf),
                              width, t, dw);
    }
    if (dst_zt->is_float128 && zc_f128_active(c)) {
        int d = zc_emit_dec_to_double(c, t, width);
        int r = zc_emit_f128_from_double(c, d);
        c->last_expr_is_float = 0;
        return r;
    }
    if (dst_zt->is_half) {
        int d = zc_emit_dec_to_double(c, t, width);
        int hb = zc_alloc_temp(c);
        zc_emit_cvtd2h(c, (uint32_t)hb, (uint32_t)d);
        int hr = zc_alloc_temp(c);
        zc_emit_cvth2d(c, (uint32_t)hr, (uint32_t)hb);
        c->last_expr_is_float = 1;
        return hr;
    }
    if (dst_zt->is_bf16) {
        int d = zc_emit_dec_to_double(c, t, width);
        int hb = zc_alloc_temp(c);
        zc_emit_cvtd2bf(c, (uint32_t)hb, (uint32_t)d);
        int hr = zc_alloc_temp(c);
        zc_emit_cvtbf2d(c, (uint32_t)hr, (uint32_t)hb);
        c->last_expr_is_float = 1;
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
            c->last_expr_is_float = 1;
            return r;
        }
        case TYPE_KIND_FLOAT: {
            int r = zc_emit_dec_to_float(c, t, width);
            c->last_expr_is_float = 1;
            return r;
        }
        case TYPE_KIND_BOOL: {
            int r = zc_emit_dec_to_bool(c, t, width);
            c->last_expr_is_float = 0;
            return r;
        }
        case TYPE_KIND_VOID:
            c->last_expr_is_float = 0;
            return t;
        default: {
            int r = zc_emit_dec_to_int_sz(c, t, width, dst_zt->size,
                                          zero_cc_type_is_unsigned(dst_zt));
            c->last_expr_is_float = 0;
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
 * the last_expr_is_float/last_expr_is_128 flags, and the FP/128-bit op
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
            if (ti->is_float128 && c && zc_f128_active(c)) return ZC_TAG_PTR;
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
    bool bad = c->last_expr_is_float
               ? cls != ZC_TAGCLS_FLOAT
               : c->last_expr_is_128
                 ? !(cls == ZC_TAGCLS_INT128 || cls == ZC_TAGCLS_UINT128)
                 : (cls == ZC_TAGCLS_FLOAT || cls == ZC_TAGCLS_INT128 ||
                    cls == ZC_TAGCLS_UINT128);
    if (!bad) return;
    size_t n = ++c->type_tag_mismatches;
    /* Report at 1st, 10th, 100th, ... mismatch (log-rate-limited). */
    size_t p = 1;
    while (p < n) p *= 10;
    if (p == n) {
        fprintf(stderr,
            "type-tag check: %zu flag/type mismatches so far "
            "(temp r%u: class=%u float=%d t128=%d)\n",
            n, (unsigned)t, (unsigned)cls, (int)c->last_expr_is_float,
            (int)c->last_expr_is_128);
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
                if (!c->last_expr_is_float) {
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
                c->last_expr_is_float = 1;
            }
            /* __bf16 rvalues: same two shapes as _Float16 above (storage
             * bits widened, or a float-model value rounded back). */
            if (hti && hti->is_bf16 && hti->kind == TYPE_KIND_SHORT) {
                if (!c->last_expr_is_float) {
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
                c->last_expr_is_float = 1;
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
        c->current_line = node->line;
        c->current_col = (uint16_t)node->col;
    }
    c->last_expr_is_128 = 0;  /* GNU __int128 (Sprint 109): 128-bit cases set it */
    c->last_expr_is_64 = 0;   /* Sprint 170 (rv32 i64): 64-bit cases set it */
    c->last_cx_valid = 0;     /* Complex (Sprint 227): complex cases set it */

    switch (node->tag) {
        case NODE_INT: {
            if (node->flags & 8u) {
                /* Imaginary integer literal (e.g. 200i, 2i):
                 * Materialize address-form complex object: (0, val). */
                size_t cesz = (node->flags & 4u) ? 8 : ((node->flags & 2u) ? 8 : 4);
                c->current_stack_frame = (c->current_stack_frame + 15) & ~15;
                c->current_stack_frame = (c->current_stack_frame + (int32_t)(cesz * 2) + 7) & ~7;
                int32_t coff = c->current_stack_frame;
                int ca = zc_alloc_temp(c);
                ir_emit_lea(c, ca, BE(c)->fp_reg, -coff);
                int zr = zc_alloc_temp(c);
                ir_emit_mov_imm(c, zr, 0);
                int vi = zc_alloc_temp(c);
                ir_emit_mov_imm(c, vi, node->int_val);
                ir_emit_store(c, zr, BE(c)->fp_reg, -coff);
                ir_emit_store(c, vi, BE(c)->fp_reg, -coff + (int)cesz);
                c->last_expr_is_float = 0;
                return ca;
            }
            int us = 0;
            int w = zero_cc_expr_int_info(c, arena, ref, &us);
            if (zc_target_is_32bit(c) && w == 8) {
                int temp = zc_alloc_temp(c);
                ir_emit_mov64_imm(c, temp, node->int_val);
                c->last_expr_is_float = 0;
                c->last_expr_is_64 = 1;
                return temp;
            }
            int temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, temp, node->int_val);
            c->last_expr_is_float = 0;
            return temp;
        }

        case NODE_VLA_SLOT: {
            /* Runtime VLA object size (C99 6.5.3.4): load the per-
             * declaration frame slot (VLA param: dim value evaluated at
             * entry; VLA local: allocation size written at the
             * declaration). int_val = c->locals index. */
            int li = (int)node->int_val;
            int temp = zc_alloc_temp(c);
            if (li >= 0 && (size_t)li < c->local_count && c->locals[li].vla_slot_off > 0) {
                ir_emit_load(c, temp, BE(c)->fp_reg, -c->locals[li].vla_slot_off);
            } else {
                ir_emit_mov_imm(c, temp, 0);  /* defensive: no slot reserved */
            }
            c->last_expr_is_float = 0;
            return temp;
        }

        case NODE_VLA_DIM_SLOT: {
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
            c->last_expr_is_float = 0;
            return temp;
        }

        case NODE_BOOL: {
            int temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, temp, node->int_val);
            c->last_expr_is_float = 0;
            return temp;
        }

        case NODE_NULLPTR: {
            int temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, temp, 0);
            c->last_expr_is_float = 0;
            return temp;
        }

        case NODE_FLOAT: {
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
                if (fl_ti && fl_ti->is_float128 && zc_f128_active(c) && node->quad_idx != 0 &&
                    node->quad_idx <= c->quad_const_count) {
                    uint64_t lo = c->quad_consts[node->quad_idx - 1][0];
                    uint64_t hi = c->quad_consts[node->quad_idx - 1][1];
                    int addr = zc_emit_f128_const(c, lo, hi);
                    c->last_expr_is_float = 0;
                    return addr;
                }
            }
            /* C99 6.2.5p10: an imaginary floating literal (`1.0iF`) is the
             * complex value 0 + v*i (value in the imaginary part).
             * Materialize an address-form complex object: (0.0, val). */
            if (node->flags & 8u) {
                size_t cesz = (node->flags & 1u) ? 4 : 8; /* l/L: double model */
                c->current_stack_frame = (c->current_stack_frame + 15) & ~15;
                c->current_stack_frame = (c->current_stack_frame + (int32_t)(cesz * 2) + 7) & ~7;
                int32_t coff = c->current_stack_frame;
                double val = node->float_val;
            {   /* a float literal is a single-precision value: round it once here */
                TypeInfo *lit_ti = ast_node_get_typeinfo(c, node);
                if (lit_ti && lit_ti->kind == TYPE_KIND_FLOAT) val = (double)(float)val;
            }
                size_t pad = (8 - (c->rodata_section.length % 8)) % 8;
                if (pad) { uint8_t z8[8] = {0}; zero_cc_buf_put_bytes(&c->rodata_section, z8, pad); }
                size_t ro_off = c->rodata_section.length;
                zero_cc_buf_put_bytes(&c->rodata_section, &val, sizeof(double));
                int ca = zc_alloc_temp(c);
                ir_emit_lea(c, ca, BE(c)->fp_reg, -coff);
                int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)cesz);
                int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, ca, o2);
                int zr = zc_alloc_temp(c);
                ir_emit_fmov_imm(c, (uint32_t)zr, (int64_t)zc_rodata_double_offset(c, 0.0));
                int vv = zc_alloc_temp(c);
                ir_emit_fmov_imm(c, (uint32_t)vv, (int64_t)ro_off);
                if (cesz == 4) {
                    ir_emit_vstoress(c, (uint32_t)ca, (uint32_t)zr);
                    ir_emit_vstoress(c, (uint32_t)a2, (uint32_t)vv);
                } else {
                    ir_emit_fstore(c, (uint32_t)zr, TEMP_NONE, -coff);
                    ir_emit_fstore(c, (uint32_t)vv, TEMP_NONE, -coff + (int)cesz);
                }
                c->last_expr_is_float = 0;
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
            size_t pad = (8 - (c->rodata_section.length % 8)) % 8;
            if (pad) { uint8_t z8[8] = {0}; zero_cc_buf_put_bytes(&c->rodata_section, z8, pad); }
            size_t rodata_offset = c->rodata_section.length;
            zero_cc_buf_put_bytes(&c->rodata_section, &val, sizeof(double));
            int temp = zc_alloc_temp(c);
            ir_emit_fmov_imm(c, (uint32_t)temp, (int64_t)rodata_offset);
            c->last_expr_is_float = 1;
            return temp;
        }

        case NODE_STRING: {
            int temp = zc_alloc_temp(c);
            if (node->s.str) {
                size_t len = node->s_len; /* may contain embedded NULs */
                if (node->flags & NODE_FLAG_WIDE) {
                    while (c->rodata_section.length % 4 != 0) {
                        zero_cc_emit_u8(&c->rodata_section, 0);
                    }
                    size_t rodata_offset = c->rodata_section.length;
                    zero_cc_buf_put_bytes(&c->rodata_section, node->s.str, len);
                    uint32_t zero = 0;
                    zero_cc_buf_put_bytes(&c->rodata_section, &zero, 4);
                    ir_emit_lea_rip(c, temp, rodata_offset);
                } else {
                    size_t rodata_offset = c->rodata_section.length;
                    zero_cc_buf_put_bytes(&c->rodata_section, node->s.str, len);
                    uint8_t zero = 0;
                    zero_cc_buf_put_bytes(&c->rodata_section, &zero, 1);
                    ir_emit_lea_rip(c, temp, rodata_offset);
                }
            } else {
                ir_emit_mov_imm(c, temp, 0);
            }
            c->last_expr_is_float = 0;
            return temp;
        }

        case NODE_IDENT: {
            const char *name = node->s.str;

            /* Special case: __func__ / __PRETTY_FUNCTION__ / __FUNCTION__
             * return a pointer to the function name string. */
            if (strcmp(name, "__func__") == 0 ||
                strcmp(name, "__PRETTY_FUNCTION__") == 0 ||
                strcmp(name, "__FUNCTION__") == 0) {
                const char *fn_name = "";
                ZeroCCFunction *cur_fn = zero_cc_get_current_fn(c);
                if (cur_fn) {
                    fn_name = cur_fn->name;
                }
                size_t len = strlen(fn_name);
                size_t rodata_offset = c->rodata_section.length;
                zero_cc_buf_put_bytes(&c->rodata_section, fn_name, len);
                zero_cc_buf_put_bytes(&c->rodata_section, "\0", 1);
                int temp = zc_alloc_temp(c);
                ir_emit_lea_rip(c, temp, rodata_offset);
                c->last_expr_is_float = 0;
                return temp;
            }

            /* Inlined function parameter substitution */
            if (c->lowering.inlining.active_depth > 0) {
                for (int p = 0; p < c->lowering.inlining.param_count; p++) {
                    if (c->lowering.inlining.param_names[p] &&
                        strcmp(name, c->lowering.inlining.param_names[p]) == 0) {
                        int p_temp = c->lowering.inlining.param_temps[p];
                        c->last_expr_is_float = c->lowering.inlining.param_is_float[p] ? 1 : 0;
                        /* Sprint 110: a 128-bit param's temp is a GPR128
                         * pair - without this, consumers (binop lowering,
                         * shifts, casts) classify it as a plain 64-bit
                         * value and silently drop the high half (O2
                         * inlining of `hi128(v)` became `hi128(zext64(v))`). */
                        c->last_expr_is_128 = c->lowering.inlining.param_is_128[p] ? 1 : 0;
                        c->last_expr_is_64 = (zc_target_is_32bit(c) && c->lowering.inlining.param_is_64[p]) ? 1 : 0;
                        return p_temp;
                    }
                }
            }

            ZeroCCSym *sym = zero_cc_find_local(c, name);
            if (sym && !sym->is_extern) {
                if ((c->lto_mode || c->opt_level >= OPT_LEVEL_O2) && c->lowering.inlining.active_depth == 0 &&
                    sym->is_param && sym->param_reg_idx >= 0 && sym->param_reg_idx < 16) {
                    ZeroCCFunction *cur_fn = zero_cc_get_current_fn(c);
                    if (cur_fn && cur_fn->lto_param_is_const[sym->param_reg_idx] &&
                        zc_lto_is_scalar_int_type(c, &sym->type)) {
                        int temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, temp, cur_fn->lto_param_const_val[sym->param_reg_idx]);
                        c->last_expr_is_float = 0;
                        c->last_expr_is_128 = 0;
                        c->last_expr_is_64 = 0;
                        return temp;
                    }
                }
                if (sym->is_promoted) {
                    c->last_expr_is_float = (sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE) ? 1 : 0;
                    return sym->promoted_vreg;
                }
                if (zero_cc_type_is_complex(&sym->type)) {
                    /* C99 _Complex: address-form value (16-byte object,
                     * real half first) - like a vector, consumers load
                     * the parts from this address. */
                    int temp = zc_sym_addr(c, sym, 0);  /* Sprint 72 */
                    c->last_expr_is_float = 0;
                    return temp;
                }
                if (sym->type.is_float128 && zc_f128_active(c)) {
                    /* __float128 (quad model): address-form value (the
                     * 16-byte object in its frame slot) - consumers read
                     * the halves from this address. */
                    int temp = zc_sym_addr(c, sym, 0);
                    c->last_expr_is_float = 0;
                    return temp;
                }
                if (sym->type.is_decimal && sym->type.size == 16 && zc_dec_active(c)) {
                    /* _Decimal128: address-form value, like __float128. */
                    int temp = zc_sym_addr(c, sym, 0);
                    c->last_expr_is_float = 0;
                    return temp;
                }
                if (sym->type.is_decimal && sym->type.size == 4 && zc_dec_active(c)) {
                    /* _Decimal32 local: the value is the raw BID
                     * pattern in an integer temp - a plain 4-byte load
                     * (the vloadss below would widen the pattern as if
                     * it were a binary float). */
                    int addr = zc_sym_addr(c, sym, 0);
                    int temp = zc_alloc_temp(c);
                    ir_emit_load_32(c, (uint32_t)temp, (uint32_t)addr);
                    c->last_expr_is_float = 0;
                    return temp;
                }
                if (sym->type.tag == TYPE_FLOAT) {
                    int addr = zc_sym_addr(c, sym, 0);  /* Sprint 72 */
                    int temp = zc_alloc_temp(c);
                    ir_emit_vloadss(c, (uint32_t)temp, (uint32_t)addr);
                    c->last_expr_is_float = 1;
                    return temp;
                } else if (sym->type.tag == TYPE_DOUBLE) {
                    /* Float load via IR for proper register allocation.
                     * Sprint 72: address-based (data section for address-
                     * taken statics, frame slot otherwise). */
                    int a = zc_sym_addr(c, sym, 0);
                    int temp = zc_alloc_temp(c);
                    ir_emit_vloadsd(c, (uint32_t)temp, (uint32_t)a);
                    c->last_expr_is_float = 1;
                    return temp;
                } else if (sym->type.tag == TYPE_ARRAY && !sym->is_vla) {
                    /* Fixed-size array decays to pointer (Sprint 72: data
                     * section for address-taken statics). */
                    int temp = zc_sym_addr(c, sym, 0);
                    c->last_expr_is_float = 0;
                    return temp;
                } else if (sym->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&sym->type)) {
                    /* GNU vector: decays to its address, like an array.
                     * Sprint 72: data section for address-taken statics. */
                    int temp = zc_sym_addr(c, sym, 0);
                    c->last_expr_is_float = 0;
                    return temp;
                } else if (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) {
                    /* By-value struct rvalue.  <=16B follows the ABI
                     * secondary-register convention used by struct returns
                     * and by-value argument marshaling: <=8B value in a
                     * temp; 9-16B value in a temp + second chunk in VREG_2
                     * (the 9-16B dereference-assignment store reads the
                     * second half from VREG_2).  >16B: first 8 bytes as a
                     * value - the by-value argument marshaling path takes
                     * the first chunk from this value and the remaining
                     * chunks directly from the local's stack slot, so the
                     * value must NOT be an address here (va-arg-4.c). */
                    if (sym->type.size <= 8) {
                        int temp = zc_alloc_temp(c);
                        zc_sym_load(c, sym, 0, temp);  /* Sprint 72 */
                        c->last_expr_is_float = 0;
                        return temp;
                    } else if (sym->type.size <= 16) {
                        int temp = zc_alloc_temp(c);
                        zc_sym_load(c, sym, 0, temp);  /* Sprint 72 */
                        zc_sym_load(c, sym, 8, VREG_2);  /* Sprint 72 */
                        c->last_expr_is_float = 0;
                        return temp;
                    } else {
                        int temp = zc_alloc_temp(c);
                        zc_sym_load(c, sym, 0, temp);  /* Sprint 72 */
                        c->last_expr_is_float = 0;
                        return temp;
                    }
                } else if (sym->type.tag == TYPE_INT128 || sym->type.tag == TYPE_UINT128) {
                    /* GNU __int128 (Sprint 109): load the full 16 bytes into a
                     * GPR128 (lo,hi) temp. */
                    int addr = zc_sym_addr(c, sym, 0);
                    int temp = zc_alloc_temp(c);
                    ir_emit_load128(c, temp, addr);
                    c->last_expr_is_float = 0;
                    c->last_expr_is_128 = 1;
                    return temp;
                } else if (zc_target_is_32bit(c) &&
                           (sym->type.tag == TYPE_INT64 || sym->type.tag == TYPE_UINT64)) {
                    /* Sprint 170 (rv32 i64) / AArch32: load the full 8 bytes into a
                     * GPR64 (lo,hi) temp. */
                    int temp = zc_alloc_temp(c);
                    zc_sym_load64(c, sym, 0, temp);
                    c->last_expr_is_float = 0;
                    c->last_expr_is_64 = 1;
                    return temp;
                } else {
                    int temp = zc_alloc_temp(c);
                    zc_sym_load(c, sym, 0, temp);  /* Sprint 72 */
                    /* 32-bit int semantics: extend narrow int locals to full
                     * 64-bit width (sign/zero per type) so overflowed values
                     * compare and store correctly. No-op for ptr/8-byte. */
                    zero_cc_emit_int_extend(c, temp, &sym->type);
                    if (c->sanitize_bool && sym->type.tag == TYPE_BOOL) {
                        ir_emit(c, (Instr){.op = OP_OVF_TRAP, .temp_dest = (uint32_t)temp,
                            .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                            .imm = ZC_OVF_OP_BOOL_ENUM, .label_idx = 0, .width = 4});
                    }
                    if (sym->is_restrict && sym->type.tag == TYPE_PTR && temp < 256) {
                        /* Each restrict pointer gets its own alias group (locals index + 1) */
                        c->lowering.temp_alias_group[temp] = (uint8_t)((sym - c->locals) + 1);
                    }
                    c->last_expr_is_float = 0;
                    return temp;
                }
            } else {
                /* TLS statics are registered globals (is_tls) - the address
                 * op below selects OP_TLS_LEA (AOT) automatically. */

                ZeroCCGlobalVar *gv = find_global_var(c, name);
                if ((!gv || (!gv->is_static && !gv->has_initializer)) && c->lto_mode && c->lto_ctx) {
                    ZeroCCGlobalVar *lgv = zero_cc_lto_find_global(c->lto_ctx, name);
                    if (lgv) gv = lgv;
                }
                if (gv) {
                    if (c->lto_mode && gv->lto_is_const_val) {
                        int temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, temp, gv->lto_const_val);
                        c->last_expr_is_float = 0;
                        c->last_expr_is_128 = 0;
                        c->last_expr_is_64 = 0;
                        return temp;
                    }

                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_global_addr(c, addr_temp, gv);
                    if (gv->type.is_float128 && zc_f128_active(c)) {
                        /* __float128 global (quad model): address-form
                         * value - consumers read the halves from the
                         * object's address. */
                        c->last_expr_is_float = 0;
                        return addr_temp;
                    }
                    if (gv->type.is_decimal && gv->type.size == 16 && zc_dec_active(c)) {
                        /* _Decimal128 global: address-form value. */
                        c->last_expr_is_float = 0;
                        return addr_temp;
                    }
                    /* Arrays, structs and vectors decay/return address, scalars load value */
                    if (gv->type.tag == TYPE_ARRAY || gv->type.tag == TYPE_STRUCT || gv->type.tag == TYPE_UNION ||
                        (gv->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&gv->type)) ||
                        zero_cc_type_is_complex(&gv->type)) {
                        /* _Complex global: address-form value (16-byte
                         * object, real half first) - consumers load the
                         * two parts from this address. */
                        c->last_expr_is_float = 0;
                        return addr_temp;
                    }
                    int val_temp = zc_alloc_temp(c);
                    if (gv->type.is_decimal && gv->type.size == 4 && zc_dec_active(c)) {
                        /* _Decimal32 global: raw BID pattern load. */
                        ir_emit_load_32(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                        c->last_expr_is_float = 0;
                        return val_temp;
                    }
                    if (gv->type.tag == TYPE_FLOAT) {
                        ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                        c->last_expr_is_float = 1;
                        return val_temp;
                    }
                    if (gv->type.tag == TYPE_DOUBLE) {
                        ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                        c->last_expr_is_float = 1;
                        return val_temp;
                    }
                    if (gv->type.tag == TYPE_INT128 || gv->type.tag == TYPE_UINT128) {
                        /* GNU __int128 (Sprint 109): load the full 16 bytes
                         * into a GPR128 (lo,hi) temp. */
                        ir_emit_load128(c, val_temp, addr_temp);
                        c->last_expr_is_float = 0;
                        c->last_expr_is_128 = 1;
                        return val_temp;
                    }
                    if (zc_target_is_32bit(c) &&
                        (gv->type.tag == TYPE_INT64 || gv->type.tag == TYPE_UINT64)) {
                        /* Sprint 170 (rv32 i64) / AArch32: load the full 8 bytes into a
                         * GPR64 (lo,hi) temp. */
                        ir_emit_load64(c, val_temp, addr_temp, 0);
                        c->last_expr_is_float = 0;
                        c->last_expr_is_64 = 1;
                        return val_temp;
                    }
                    size_t gv_sz = gv->size > 0 ? gv->size : 4;
                    if (gv_sz == 1) ir_emit_load_byte(c, val_temp, addr_temp);
                    else if (gv_sz == 2) ir_emit_load_16(c, val_temp, addr_temp);
                    else if (gv_sz == 4) ir_emit_load_32(c, val_temp, addr_temp);
                    else ir_emit_deref(c, val_temp, addr_temp);
                    /* Width-aware loads zero-extend; complete sign extension
                     * for signed narrow ints (e.g. `int g=-1`). */
                    zero_cc_emit_int_extend(c, val_temp, &gv->type);
                    if (c->sanitize_bool && gv->type.tag == TYPE_BOOL) {
                        ir_emit(c, (Instr){.op = OP_OVF_TRAP, .temp_dest = (uint32_t)val_temp,
                            .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                            .imm = ZC_OVF_OP_BOOL_ENUM, .label_idx = 0, .width = 4});
                    }
                    c->last_expr_is_float = 0;
                    return val_temp;
                }
                ZeroCCEnumConst *ec = zero_cc_find_enum_const(c, name);
                if (ec) {
                    int temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, temp, ec->value);
                    c->last_expr_is_float = 0;
                    return temp;
                }
                ZeroCCFunction *fn = zero_cc_find_function(c, name);
                if (fn) {
                    fn->is_addr_taken = true;
                    int temp = zc_lower_fn_value(c, fn);
                    if (temp < 0) return -1;
                    if (fn->is_external) {
                        /* Extern object: load its value through the patched
                         * address. FP types must stay in the FP pipeline -
                         * an integer deref would load the IEEE-754 bits
                         * (cross-TU `double g;` regression). */
                        if (fn->return_type.tag == TYPE_FLOAT) {
                            int ftemp = zc_alloc_temp(c);
                            ir_emit_vloadss(c, (uint32_t)ftemp, (uint32_t)temp);
                            c->last_expr_is_float = 1;
                            return ftemp;
                        }
                        if (fn->return_type.tag == TYPE_DOUBLE) {
                            int ftemp = zc_alloc_temp(c);
                            ir_emit_vloadsd(c, (uint32_t)ftemp, (uint32_t)temp);
                            c->last_expr_is_float = 1;
                            return ftemp;
                        }
                        if (fn->return_type.tag == TYPE_ARRAY ||
                            fn->return_type.tag == TYPE_STRUCT ||
                            fn->return_type.tag == TYPE_UNION) {
                            /* Extern array or struct (`extern S s;`, `extern unsigned long aa[];`):
                             * the identifier decays to the object's address - no
                             * value load (multi-chunk copies and member accesses
                             * index from this address). */
                            c->last_expr_is_float = 0;
                            return temp;
                        }
                        int val_temp = zc_alloc_temp(c);
                        size_t ext_sz = fn->return_type.size > 0 ? fn->return_type.size : 8;
                        if (ext_sz == 1) ir_emit_load_byte(c, val_temp, temp);
                        else if (ext_sz == 2) ir_emit_load_16(c, val_temp, temp);
                        else if (ext_sz == 4) ir_emit_load_32(c, val_temp, temp);
                        else ir_emit_deref(c, val_temp, temp);
                        c->last_expr_is_float = 0;
                        return val_temp;
                    }
                    c->last_expr_is_float = 0;
                    return temp;
                }
                return TEMP_NONE;
            }
        }

        case NODE_BINOP:
            return lower_expr_binop(c, arena, node);

        case NODE_COMMA:
            lower_expr(c, arena, node->left);
            return lower_expr(c, arena, node->right);

        case NODE_LABEL_ADDR: {
            /* Cross-scope `&&label` (nested function taking the address of
             * an ANCESTOR function's label - c-torture 920415-1): the
             * label's OP_LABEL is emitted in the ancestor's MC pass, so
             * carry the owner's function index; the MC layer resolves the
             * text offset through user_label_offsets (same table as
             * OP_NONLOCAL_GOTO). */
            ZeroCCFunction *cur_la = &c->functions[c->lowering.current_func_idx];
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
                    if (!c->functions[ai].is_nested) break;
                    ai = c->functions[ai].nested_enclosing_fn_idx;
                }
                for (int ci = 0; ci < la_n && !la_found_ancestor; ci++) {
                    ZeroCCFunction *af = &c->functions[la_chain[ci]];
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
            c->last_expr_is_float = 0;
            return temp;
        }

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

        case NODE_TERNARY: {
            /* C23 decimal ternary: both arms convert to the result
             * width's value form; the selected arm moves into the
             * result (D128: copied into a fresh object). */
            {
                TypeInfo *dt_ti = ast_node_get_typeinfo(c, node);
                int dw = zc_dec_width_ti(dt_ti);
                if (dw && zc_dec_active(c)) {
                    ZeroCCASTNode *dc_node = zero_cc_ast_get(arena, node->left);
                    TypeInfo *dc_ti = dc_node ? ast_node_get_typeinfo(c, dc_node) : NULL;
                    int cond_temp = lower_expr(c, arena, node->left);
                    if (dc_ti && dc_ti->is_decimal) {
                        cond_temp = zc_emit_dec_to_bool(c, cond_temp, zc_dec_width_ti(dc_ti));
                    } else if (c->last_expr_is_float) {
                        int zero_i = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, (uint32_t)zero_i, 0);
                        int zero_f = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)zero_f, (uint32_t)zero_i);
                        int cmp_i = zc_alloc_temp(c);
                        ir_emit_cmp(c, (uint32_t)cond_temp, (uint32_t)zero_f);
                        ir_emit_cond_set(c, (uint32_t)cmp_i, CC_NE);
                        cond_temp = cmp_i;
                    }
                    c->last_expr_is_float = 0;
                    int res_obj = (dw == 128) ? zc_f128_new_obj(c) : zc_alloc_temp(c);
                    uint16_t d_else = (uint16_t)c->ir_next_label++;
                    uint16_t d_end = (uint16_t)c->ir_next_label++;
                    ir_emit_je(c, (uint32_t)cond_temp, d_else);
                    {
                        int tv = zc_dec_lower_value(c, arena, node->right, dw);
                        if (dw == 128) {
                            int t128 = zc_alloc_temp(c);
                            ir_emit_load128(c, (uint32_t)t128, (uint32_t)tv);
                            ir_emit_store128(c, (uint32_t)t128, (uint32_t)res_obj);
                        } else if (dw == 64) {
                            ir_emit_fmov(c, (uint32_t)res_obj, (uint32_t)tv);
                        } else {
                            ir_emit_mov_reg(c, (uint32_t)res_obj, (uint32_t)tv);
                        }
                    }
                    ir_emit_jmp(c, d_end);
                    ir_emit_label(c, d_else);
                    {
                        int ev = zc_dec_lower_value(c, arena, node->aux.alt, dw);
                        if (dw == 128) {
                            int t128 = zc_alloc_temp(c);
                            ir_emit_load128(c, (uint32_t)t128, (uint32_t)ev);
                            ir_emit_store128(c, (uint32_t)t128, (uint32_t)res_obj);
                        } else if (dw == 64) {
                            ir_emit_fmov(c, (uint32_t)res_obj, (uint32_t)ev);
                        } else {
                            ir_emit_mov_reg(c, (uint32_t)res_obj, (uint32_t)ev);
                        }
                    }
                    ir_emit_label(c, d_end);
                    c->last_expr_is_float = (dw == 64);
                    return res_obj;
                }
            }
            /* __float128 ternary (quad model): both arms convert to
             * address-form quad objects; the selected arm is copied
             * into a fresh result object. */
            {
                TypeInfo *qt_ti = ast_node_get_typeinfo(c, node);
                if (qt_ti && qt_ti->is_float128 && zc_f128_active(c)) {
                    ZeroCCASTNode *qc_node = zero_cc_ast_get(arena, node->left);
                    TypeInfo *qc_ti = qc_node ? ast_node_get_typeinfo(c, qc_node) : NULL;
                    int cond_temp = lower_expr(c, arena, node->left);
                    if (qc_ti && qc_ti->is_float128 && zc_f128_active(c)) {
                        cond_temp = zc_emit_f128_to_bool(c, cond_temp);
                    } else if (c->last_expr_is_float) {
                        int zero_i = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, zero_i, 0);
                        int zero_f = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)zero_f, (uint32_t)zero_i);
                        int cmp_i = zc_alloc_temp(c);
                        ir_emit_cmp(c, (uint32_t)cond_temp, (uint32_t)zero_f);
                        ir_emit_cond_set(c, (uint32_t)cmp_i, CC_NE);
                        cond_temp = cmp_i;
                    }
                    c->last_expr_is_float = 0;
                    int res_obj = zc_f128_new_obj(c);
                    uint16_t q_else = c->ir_next_label++;
                    uint16_t q_end = c->ir_next_label++;
                    ir_emit_je(c, (uint32_t)cond_temp, q_else);
                    {
                        int tv = zc_f128_lower_value(c, arena, node->right);
                        int t128 = zc_alloc_temp(c);
                        ir_emit_load128(c, t128, tv);
                        ir_emit_store128(c, t128, res_obj);
                    }
                    ir_emit_jmp(c, q_end);
                    ir_emit_label(c, q_else);
                    {
                        int ev = zc_f128_lower_value(c, arena, node->aux.alt);
                        int t128 = zc_alloc_temp(c);
                        ir_emit_load128(c, t128, ev);
                        ir_emit_store128(c, t128, res_obj);
                    }
                    ir_emit_label(c, q_end);
                    c->last_expr_is_float = 0;
                    return res_obj;
                }
            }
            int64_t tern_const_cond = 0;
            if (c->lto_mode && zc_ast_const_eval(c, arena, node->left, &tern_const_cond)) {
                ASTRef chosen = tern_const_cond ? node->right : node->aux.alt;
                ASTRef untaken = tern_const_cond ? node->aux.alt : node->right;
                TypeInfo *tern_ti = ast_node_get_typeinfo(c, node);
                bool is_struct_tern = type_is_struct_or_union(tern_ti);
                if (!is_struct_tern) {
                    ZeroCCASTNode *cn = zero_cc_ast_get(arena, chosen);
                    TypeInfo *cti = cn ? ast_node_get_typeinfo(c, cn) : NULL;
                    if (type_is_struct_or_union(cti)) is_struct_tern = true;
                }
                int other_is_fp = is_struct_tern ? 0 : ast_expr_is_fp(c, arena, untaken);
                int res_t = is_struct_tern ? zero_cc_lower_lvalue_addr(c, arena, chosen) : (int)TEMP_NONE;
                if (res_t == TEMP_NONE) res_t = lower_expr(c, arena, chosen);
                if (!is_struct_tern && other_is_fp && !c->last_expr_is_float) {
                    int conv = zc_alloc_temp(c);
                    conv = zc_emit_int_to_double_node(c, arena, chosen, res_t, zc_node_is_f32(c, node));
                    res_t = conv;
                    c->last_expr_is_float = 1;
                }
                if (!is_struct_tern && tern_ti && !c->last_expr_is_float &&
                    zc_target_is_32bit(c) &&
                    (tern_ti->kind == TYPE_KIND_LONG && type_size(tern_ti) == 8) && !c->last_expr_is_64) {
                    int c64 = zc_alloc_temp(c);
                    if (tern_ti->modifiers & TYPE_MOD_UNSIGNED) ir_emit_zext32_64(c, c64, res_t);
                    else ir_emit_sext32_64(c, c64, res_t);
                    res_t = c64;
                    c->last_expr_is_64 = 1;
                }
                return res_t;
            }
            /* Ternary (cond ? then : else) using standard IR.
             *
             * FP arms (Sprint 40): the result temp must be XMM-class, so
             * it must be DEFINED by an FP op (the allocator derives a
             * temp's register class from its defining opcode).  The
             * pre-Sprint-40 code always emitted a GPR MOV_REG and marked
             * the result non-float, so `c ? fa : fb` read an uninitialized
             * GPR and a trailing `(int)` cast lowered to SEXT32 instead
             * of CVTTSD2SI.  Mixed int/FP arms follow the C usual
             * arithmetic conversion: the int arm is cvtsi2sd'd.  The
             * then-arm move is emitted before the else arm is lowered, so
             * the else arm's floatness is predicted with ast_expr_is_fp
             * (conservative: unknown shapes stay on the old int path). */
            int cond_temp = lower_expr(c, arena, node->left);
            {
                /* __float128 condition (quad model): the lowered value
                 * is an object ADDRESS - test the quad value itself,
                 * whatever the arms' type. */
                ZeroCCASTNode *qc_node = zero_cc_ast_get(arena, node->left);
                TypeInfo *qc_ti = qc_node ? ast_node_get_typeinfo(c, qc_node) : NULL;
                if (qc_ti && qc_ti->is_float128 && zc_f128_active(c)) {
                    cond_temp = zc_emit_f128_to_bool(c, cond_temp);
                    c->last_expr_is_float = 0;
                }
                if (qc_ti && qc_ti->is_decimal && zc_dec_active(c)) {
                    /* Decimal condition: test the BID value itself. */
                    cond_temp = zc_emit_dec_to_bool(c, cond_temp, zc_dec_width_ti(qc_ti));
                    c->last_expr_is_float = 0;
                }
            }
            if (c->last_expr_is_float) {
                int zero_i = zc_alloc_temp(c);
                ir_emit_mov_imm(c, zero_i, 0);
                int zero_f = zc_alloc_temp(c);
                ir_emit_cvtsi2sd(c, (uint32_t)zero_f, (uint32_t)zero_i);
                int cmp_i = zc_alloc_temp(c);
                ir_emit_cmp(c, cond_temp, zero_f);
                ir_emit_cond_set(c, cmp_i, CC_NE);
                cond_temp = cmp_i;
                c->last_expr_is_float = 0;
            } else if (zc_target_is_32bit(c) && c->last_expr_is_64) {
                int zero64 = zc_alloc_temp(c);
                ir_emit_mov64_imm(c, zero64, 0);
                ir_emit_cmp64(c, cond_temp, zero64);
                int cmp_i = zc_alloc_temp(c);
                ir_emit_cond_set(c, cmp_i, CC_NE);
                cond_temp = cmp_i;
                c->last_expr_is_64 = 0;
            } else if (c->last_expr_is_128) {
                /* Bare __int128 condition: nonzero iff either half is
                 * nonzero - reduce to lo|hi so the branch below tests
                 * both halves, not just the low one. */
                int lo = zc_alloc_temp(c); ir_emit_lo128(c, lo, cond_temp);
                int hi = zc_alloc_temp(c); ir_emit_hi128(c, hi, cond_temp);
                int both = zc_alloc_temp(c); ir_emit_or(c, both, lo, hi);
                cond_temp = both;
                c->last_expr_is_128 = 0;
            }
            int res_temp = zc_alloc_temp(c);
            uint16_t else_label = c->ir_next_label++;
            uint16_t end_label = c->ir_next_label++;

            int else_may_be_fp = ast_expr_is_fp(c, arena, node->aux.alt);

            ir_emit_je(c, (uint32_t)cond_temp, else_label);

            TypeInfo *tern_ti = ast_node_get_typeinfo(c, node);
            bool is_struct_tern = type_is_struct_or_union(tern_ti);
            if (!is_struct_tern) {
                ZeroCCASTNode *rn = zero_cc_ast_get(arena, node->right);
                TypeInfo *rti = rn ? ast_node_get_typeinfo(c, rn) : NULL;
                if (type_is_struct_or_union(rti)) is_struct_tern = true;
            }

            int then_temp = is_struct_tern ? zero_cc_lower_lvalue_addr(c, arena, node->right) : (int)TEMP_NONE;
            if (then_temp == TEMP_NONE) then_temp = lower_expr(c, arena, node->right);
            int then_fp = is_struct_tern ? 0 : c->last_expr_is_float;
            int then_64 = (zc_target_is_32bit(c) && c->last_expr_is_64);
            int then_128 = is_struct_tern ? 0 : c->last_expr_is_128;
            /* __int128 ternary: an arm that is a GPR128 value must move
             * into the result with a 128-bit move (the plain mov_reg
             * below copied only the low half) and the result must carry
             * last_expr_is_128. The result type decides: both arms
             * convert to it under the usual arithmetic conversions. */
            bool tern_fp = tern_ti && type_is_floating(tern_ti) && !zc_target_is_32bit(c);
            bool tern_is_128 = !is_struct_tern && !tern_fp &&
                (then_128 || (tern_ti && tern_ti->kind == TYPE_KIND_INT128));

            if (tern_is_128) {
                if (!then_128) {
                    ZeroCCASTNode *tn = zero_cc_ast_get(arena, node->right);
                    const TypeInfo *tti = tn ? ast_node_get_typeinfo(c, tn) : NULL;
                    int w = zc_alloc_temp(c);
                    if (tti && (tti->modifiers & TYPE_MOD_UNSIGNED)) ir_emit_zext64_128(c, w, then_temp);
                    else ir_emit_sext64_128(c, w, then_temp);
                    then_temp = w;
                }
                ir_emit_mov128(c, res_temp, then_temp);
            } else if (then_fp || else_may_be_fp) {
                if (then_fp) {
                    ir_emit_fmov(c, (uint32_t)res_temp, (uint32_t)then_temp);
                } else {
                    int conv = zc_alloc_temp(c);
                    conv = zc_emit_int_to_double_node(c, arena, node->right, then_temp, zc_node_is_f32(c, node));
                    ir_emit_fmov(c, (uint32_t)res_temp, (uint32_t)conv);
                }
            } else if (then_64) {
                ir_emit_mov64(c, res_temp, then_temp);
            } else {
                ir_emit_mov_reg(c, res_temp, then_temp);
            }
            ir_emit_jmp(c, end_label);

            ir_emit_label(c, else_label);
            int else_temp = is_struct_tern ? zero_cc_lower_lvalue_addr(c, arena, node->aux.alt) : (int)TEMP_NONE;
            if (else_temp == TEMP_NONE) else_temp = lower_expr(c, arena, node->aux.alt);
            int else_fp = is_struct_tern ? 0 : c->last_expr_is_float;
            int else_64 = (zc_target_is_32bit(c) && c->last_expr_is_64);
            int else_128 = is_struct_tern ? 0 : c->last_expr_is_128;
            int fp_result = is_struct_tern ? 0 : (then_fp || else_fp || else_may_be_fp);
            int is_64_result = (then_64 || else_64);
            int is_128_result = !tern_fp && (tern_is_128 || else_128);

            if (is_128_result) {
                if (!else_128) {
                    ZeroCCASTNode *en = zero_cc_ast_get(arena, node->aux.alt);
                    const TypeInfo *eti = en ? ast_node_get_typeinfo(c, en) : NULL;
                    int w = zc_alloc_temp(c);
                    if (eti && (eti->modifiers & TYPE_MOD_UNSIGNED)) ir_emit_zext64_128(c, w, else_temp);
                    else ir_emit_sext64_128(c, w, else_temp);
                    else_temp = w;
                }
                ir_emit_mov128(c, res_temp, else_temp);
            } else if (fp_result) {
                if (else_fp) {
                    ir_emit_fmov(c, (uint32_t)res_temp, (uint32_t)else_temp);
                } else {
                    int conv = zc_alloc_temp(c);
                    conv = zc_emit_int_to_double_node(c, arena, node->aux.alt, else_temp, zc_node_is_f32(c, node));
                    ir_emit_fmov(c, (uint32_t)res_temp, (uint32_t)conv);
                }
            } else if (is_64_result) {
                if (!else_64) {
                    int c64 = zc_alloc_temp(c);
                    ir_emit_sext32_64(c, c64, else_temp);
                    else_temp = c64;
                }
                ir_emit_mov64(c, res_temp, else_temp);
            } else {
                ir_emit_mov_reg(c, res_temp, else_temp);
            }

            ir_emit_label(c, end_label);
            c->last_expr_is_float = fp_result;
            c->last_expr_is_64 = is_64_result;
            c->last_expr_is_128 = is_128_result;
            return res_temp;
        }

        case NODE_COMPOUND_LIT: {
            ZeroCCSym *sym = lowering_local_sym(c, node, node->s.str);
            if (!sym) {
                if (node->left != AST_NULL) return lower_expr(c, arena, node->left);
                return TEMP_NONE;
            }
            if (sym->is_static_local) {
                ZeroCCGlobalVar *gv = find_global_var(c, sym->static_global_name);
                int addr_temp = zc_alloc_temp(c);
                ir_emit_global_addr(c, addr_temp, gv);
                if (sym->type.tag == TYPE_ARRAY) {
                    c->last_expr_is_float = 0;
                    return addr_temp;
                }
                if (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) {
                    if (sym->type.size <= 8) {
                        int val_temp = zc_alloc_temp(c);
                        ir_emit_load(c, val_temp, addr_temp, 0);
                        c->last_expr_is_float = 0;
                        return val_temp;
                    } else if (sym->type.size <= 16) {
                        int val_temp = zc_alloc_temp(c);
                        ir_emit_load(c, val_temp, addr_temp, 0);
                        ir_emit_load(c, VREG_2, addr_temp, 8);
                        c->last_expr_is_float = 0;
                        return val_temp;
                    } else {
                        c->last_expr_is_float = 0;
                        return addr_temp;
                    }
                }
                int val_temp = zc_alloc_temp(c);
                if (sym->type.size == 1) {
                    ir_emit_load_byte(c, val_temp, addr_temp);
                } else if (sym->type.size == 2) {
                    ir_emit_load_16(c, val_temp, addr_temp);
                } else if (sym->type.size == 4) {
                    ir_emit_load_32(c, val_temp, addr_temp);
                } else {
                    ir_emit_load(c, val_temp, addr_temp, 0);
                }
                c->last_expr_is_float = (sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE);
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
                /* Sprint 44: elements stamped with an absolute placement by
                 * the brace-initializer parser (nested sub-aggregate
                 * designators, .member[i], [i..j] ranges) bypass the
                 * flat-leaf cursor logic below. */
                if ((elem_node->desig_idx & ZC_INIT_ABS_TAG) != 0) {
                    size_t abs_off = ZC_INIT_ABS_OFF(elem_node->desig_idx);
                    size_t abs_sz = ZC_INIT_ABS_SIZE(elem_node->desig_idx);
                    int32_t abs_store_off = -(sym->stack_offset - (int32_t)abs_off);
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
                        int unit = zc_alloc_temp(c);
                        ir_emit_load128(c, unit, addr_temp);
                        if (bf_sso) unit = zc_emit_unit_bswap128(c, unit);
                        int val128 = val_temp;
                        if (!c->last_expr_is_128) {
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
                        uint64_t vmask = (bw >= 64) ? ~0ULL : ((1ULL << bw) - 1);
                        uint64_t fmask = (bw >= 64) ? ~0ULL : (vmask << boff);
                        int addr_temp = zc_alloc_temp(c);
                        ir_emit_lea(c, addr_temp, TEMP_NONE, abs_store_off);
                        int cur_temp = zc_alloc_temp(c);
                        if (abs_sz == 1) ir_emit_load_byte(c, cur_temp, addr_temp);
                        else if (abs_sz == 2) ir_emit_load_16(c, cur_temp, addr_temp);
                        else if (abs_sz == 4) ir_emit_load_32(c, cur_temp, addr_temp);
                        else ir_emit_deref(c, cur_temp, addr_temp);
                        if (bf_sso) {
                            cur_temp = zc_emit_unit_bswap(c, cur_temp, (int)abs_sz);
                        }
                        int cmask_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, cmask_temp, (int64_t)(~fmask));
                        int cleared_temp = zc_alloc_temp(c);
                        ir_emit_and(c, cleared_temp, cur_temp, cmask_temp);
                        int vmask_temp = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, vmask_temp, (int64_t)vmask);
                        int mval_temp = zc_alloc_temp(c);
                        ir_emit_and(c, mval_temp, val_temp, vmask_temp);
                        if (boff > 0) {
                            int sh_temp = zc_alloc_temp(c);
                            ir_emit_mov_imm(c, sh_temp, (int32_t)boff);
                            int shval_temp = zc_alloc_temp(c);
                            ir_emit_shl(c, shval_temp, mval_temp, sh_temp);
                            mval_temp = shval_temp;
                        }
                        int new_temp = zc_alloc_temp(c);
                        ir_emit_or(c, new_temp, cleared_temp, mval_temp);
                        if (bf_sso) {
                            new_temp = zc_emit_unit_bswap(c, new_temp, (int)abs_sz);
                        }
                        int saddr_temp = zc_alloc_temp(c);
                        ir_emit_lea(c, saddr_temp, TEMP_NONE, abs_store_off);
                        if (abs_sz == 1) ir_emit_store_byte(c, new_temp, saddr_temp);
                        else if (abs_sz == 2) ir_emit_store_16(c, new_temp, saddr_temp);
                        else if (abs_sz == 4) ir_emit_store_32(c, new_temp, saddr_temp);
                        else ir_emit_store(c, new_temp, BE(c)->fp_reg, abs_store_off);
                        cur_ref = elem_node->next;
                        continue;
                    }
                    /* Struct element whose RHS lowers to an address (a struct
                     * member like `s->d` in `{ ..., s->d }`): copy the whole
                     * element, not the 8-byte pointer (c-torture 20071202-1).
                     * The ABS size code caps at 8, so recover the true member
                     * size from the type layout when the target is a struct. */
                    if (abs_sz >= 8 && ast_expr_is_struct_addr(c, arena, cur_ref)) {
                        size_t real_sz = abs_sz;
                        if (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) {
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
                        int dst_t = zc_alloc_temp(c);
                        ir_emit_lea(c, dst_t, TEMP_NONE, abs_store_off);
                        zero_cc_emit_struct_copy_to_addr(c, arena, dst_t, real_sz, cur_ref, val_temp);
                        c->last_expr_is_float = 0;
                        cur_ref = elem_node->next;
                        continue;
                    }
                    if (abs_sz == 2 && zc_type_offset_is_half(&sym->type, abs_off))
                        val_temp = zc_half_init_bits(c, val_temp);
                    if (abs_sz == 2 && zc_type_offset_is_bf16(&sym->type, abs_off))
                        val_temp = zc_bf16_init_bits(c, val_temp);
                    if (zc_type_offset_is_int128(&sym->type, abs_off)) {
                        /* __int128 element: the ABS size code caps at 8,
                         * so store the full 16-byte value. An FP element
                         * converts to int64 first; a narrower integer
                         * element widens (sign/zero per its type). */
                        if (c->last_expr_is_float) {
                            int conv = zc_alloc_temp(c);
                            ir_emit_cvttsd2si(c, (uint32_t)conv, (uint32_t)val_temp);
                            val_temp = conv;
                            c->last_expr_is_float = 0;
                        }
                        if (!c->last_expr_is_128) {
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
                        c->last_expr_is_float = 0;
                        c->last_expr_is_128 = 0;
                        cur_ref = elem_node->next;
                        continue;
                    }
                    if (zc_f128_active(c) &&
                        zc_type_offset_is_float128(&sym->type, abs_off)) {
                        /* __float128 element (quad model): the ABS size
                         * code caps at 8, so a quad member arrives here
                         * as an 8-byte "double" element; convert the
                         * value to an address-form quad object and copy
                         * its full 16 bytes. */
                        TypeInfo *eti = ast_node_get_typeinfo(c, elem_node);
                        int obj = zc_f128_convert_temp(c, val_temp, eti);
                        int addr_temp = zc_alloc_temp(c);
                        ir_emit_lea(c, addr_temp, TEMP_NONE, abs_store_off);
                        int t128 = zc_alloc_temp(c);
                        ir_emit_load128(c, t128, obj);
                        ir_emit_store128(c, t128, addr_temp);
                        c->last_expr_is_float = 0;
                        cur_ref = elem_node->next;
                        continue;
                    }
                    if (zc_dec_active(c) &&
                        zc_type_offset_is_decimal128(&sym->type, abs_off)) {
                        /* _Decimal128 element: copy its 16 bytes as an object. */
                        TypeInfo *eti = ast_node_get_typeinfo(c, elem_node);
                        int obj = zc_dec_from_value(c, val_temp, eti, 128);
                        int addr_temp = zc_alloc_temp(c);
                        ir_emit_lea(c, addr_temp, TEMP_NONE, abs_store_off);
                        int t128 = zc_alloc_temp(c);
                        ir_emit_load128(c, t128, obj);
                        ir_emit_store128(c, t128, addr_temp);
                        c->last_expr_is_float = 0;
                        cur_ref = elem_node->next;
                        continue;
                    }
                    bool abs_is_float = zc_type_offset_is_float(&sym->type, abs_off);
                    if (abs_is_float && !c->last_expr_is_float) {
                        val_temp = zc_emit_int_to_fp(c, val_temp, ast_node_get_typeinfo(c, elem_node), abs_sz == 4);
                    } else if (!abs_is_float && c->last_expr_is_float) {
                        int conv = zc_alloc_temp(c);
                        ir_emit_cvttsd2si(c, (uint32_t)conv, (uint32_t)val_temp);
                        val_temp = conv;
                        c->last_expr_is_float = 0;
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
                            c->last_expr_is_float = 0;
                        } else {
                            ir_emit_store_32(c, val_temp, addr_temp);
                        }
                    } else {
                        if (abs_is_float) {
                            int addr_temp = zc_alloc_temp(c);
                            ir_emit_lea(c, addr_temp, TEMP_NONE, abs_store_off);
                            ir_emit_vstoresd(c, (uint32_t)addr_temp, (uint32_t)val_temp);
                            c->last_expr_is_float = 0;
                        } else if (zc_store_i64_leaf32(c, elem_node, val_temp, abs_store_off, abs_sz)) {
                            c->last_expr_is_float = 0;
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
                if (elem_size >= 8 && ast_expr_is_struct_addr(c, arena, cur_ref)) {
                    int dst_t = zc_alloc_temp(c);
                    ir_emit_lea(c, dst_t, TEMP_NONE, store_offset);
                    zero_cc_emit_struct_copy_to_addr(c, arena, dst_t, elem_size, cur_ref, val_temp);
                    c->last_expr_is_float = 0;
                    idx++;
                    cur_ref = elem_node->next;
                    continue;
                }
                if (elem_size == 2 && zc_type_offset_is_half(&sym->type, elem_offset))
                    val_temp = zc_half_init_bits(c, val_temp);
                if (elem_size == 2 && zc_type_offset_is_bf16(&sym->type, elem_offset))
                    val_temp = zc_bf16_init_bits(c, val_temp);
                bool elem_is_f128 = elem_size == 16 && zc_f128_active(c) &&
                                    zc_type_offset_is_float128(&sym->type, elem_offset);
                bool elem_is_d128 = elem_size == 16 && zc_dec_active(c) &&
                                    zc_type_offset_is_decimal128(&sym->type, elem_offset);
                bool elem_is_i128 = elem_size == 16 &&
                                    zc_type_offset_is_int128(&sym->type, elem_offset);
                if (!elem_is_f128 && !elem_is_d128 && elem_is_float && !c->last_expr_is_float) {
                    val_temp = zc_emit_int_to_fp(c, val_temp, ast_node_get_typeinfo(c, elem_node), elem_size == 4);
                } else if (!elem_is_f128 && !elem_is_d128 && !elem_is_float && c->last_expr_is_float) {
                    int conv = zc_alloc_temp(c);
                    ir_emit_cvttsd2si(c, (uint32_t)conv, (uint32_t)val_temp);
                    val_temp = conv;
                    c->last_expr_is_float = 0;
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
                    int t128 = zc_alloc_temp(c);
                    ir_emit_load128(c, t128, obj);
                    ir_emit_store128(c, t128, addr_temp);
                } else if (elem_is_d128) {
                    /* _Decimal128 leaf: same 16-byte copy treatment. */
                    TypeInfo *eti = ast_node_get_typeinfo(c, elem_node);
                    int obj = zc_dec_from_value(c, val_temp, eti, 128);
                    int addr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, addr_temp, TEMP_NONE, store_offset);
                    int t128 = zc_alloc_temp(c);
                    ir_emit_load128(c, t128, obj);
                    ir_emit_store128(c, t128, addr_temp);
                    c->last_expr_is_float = 0;
                } else if (elem_is_i128) {
                    /* __int128 leaf: store the full 16-byte value (the
                     * generic path stores only the low 8). An FP source
                     * was converted to int64 by the block above; a
                     * narrower integer source widens per its signedness. */
                    if (!c->last_expr_is_128) {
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
                    c->last_expr_is_float = 0;
                    c->last_expr_is_128 = 0;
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
                        c->last_expr_is_float = 0;
                    } else {
                        ir_emit_store_32(c, val_temp, addr_temp);
                    }
                } else {
                    if (elem_is_float) {
                        int addr_temp = zc_alloc_temp(c);
                        ir_emit_lea(c, addr_temp, TEMP_NONE, store_offset);
                        ir_emit_vstoresd(c, (uint32_t)addr_temp, (uint32_t)val_temp);
                        c->last_expr_is_float = 0;
                    } else if (zc_store_i64_leaf32(c, elem_node, val_temp, store_offset, elem_size)) {
                        c->last_expr_is_float = 0;
                    } else {
                        ir_emit_store(c, val_temp, BE(c)->fp_reg, store_offset);
                    }
                }
                idx++;
                cur_ref = elem_node->next;
            }
            if (sym->type.tag == TYPE_ARRAY) {
                int ptr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, ptr_temp, BE(c)->fp_reg, -sym->stack_offset);
                c->last_expr_is_float = 0;
                return ptr_temp;
            } else if (sym->type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&sym->type)) {
                /* GNU vector compound literal: the value is in place; consumers
                 * (binops, calls, assignments) read lanes through the address. */
                int ptr_temp = zc_alloc_temp(c);
                ir_emit_lea(c, ptr_temp, BE(c)->fp_reg, -sym->stack_offset);
                c->last_expr_is_float = 0;
                return ptr_temp;
            } else if (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) {
                if (sym->type.size <= 8) {
                    int val_temp = zc_alloc_temp(c);
                    ir_emit_load(c, val_temp, BE(c)->fp_reg, -sym->stack_offset);
                    c->last_expr_is_float = 0;
                    return val_temp;
                } else if (sym->type.size <= 16) {
                    int val_temp = zc_alloc_temp(c);
                    ir_emit_load(c, val_temp, BE(c)->fp_reg, -sym->stack_offset);
                    /* Second chunk in the ABI secondary value register
                     * (VREG_2: rdx on x86-64, x1 on AArch64, a1 on RISC-V)
                     * — same convention as 9-16 byte struct returns and
                     * by-value argument marshaling. */
                    ir_emit_load(c, VREG_2, BE(c)->fp_reg, -(sym->stack_offset - 8));
                    c->last_expr_is_float = 0;
                    return val_temp;
                } else {
                    int ptr_temp = zc_alloc_temp(c);
                    ir_emit_lea(c, ptr_temp, BE(c)->fp_reg, -sym->stack_offset);
                    c->last_expr_is_float = 0;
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
                c->last_expr_is_float = 0;
                return val_temp;
            }
        }

        case NODE_STMT_EXPR: {
            ZeroCCASTNode *block = zero_cc_ast_get(arena, node->left);
            if (!block) return TEMP_NONE;

            c->lowering.vla.block_depth++;

            /* Statement-expression scope (C11 6.9.1.6): the block's
             * declarations are invisible to later sibling statement
             * expressions redeclaring the same name. The parser recorded
             * the block's local-count range in aux.alt/aux.step (same
             * metadata as NODE_BLOCK); cap the lookup here because this
             * path lowers the block's statements directly instead of going
             * through lower_node(NODE_BLOCK). */
            int32_t saved_se_bound = c->local_lookup_bound;
            if (block->aux.step != 0) c->local_lookup_bound = (int32_t)(block->aux.step - 1);

            int res_temp = TEMP_NONE;
            ASTRef stmt = block->left;
            while (stmt != AST_NULL) {
                ZeroCCASTNode *snode = zero_cc_ast_get(arena, stmt);
                if (!snode) break;
                if (snode->next == AST_NULL && snode->tag == NODE_EXPR_STMT && snode->left != AST_NULL) {
                    res_temp = lower_expr(c, arena, snode->left);
                } else {
                    lower_node(c, arena, stmt);
                }
                stmt = snode->next;
            }

            c->local_lookup_bound = saved_se_bound;
            c->lowering.vla.block_depth--;
            return res_temp;
        }

        case NODE_INDEX: {
            if (c->lto_mode && c->lto_ctx) {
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
                        c->last_expr_is_float = 0;
                        c->last_expr_is_128 = 0;
                        c->last_expr_is_64 = (asz == 8);
                        return temp;
                    }
                }
            }
            /* Array indexing: base[index] */
            int array_temp = lower_expr(c, arena, node->left);
            int index_temp = lower_expr(c, arena, node->right);

            /* Determine element size */
            size_t elem_size = 4;
            TypeInfo *elem_ti = ast_node_get_typeinfo(c, node);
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
                    elem_size = (ln->flags & NODE_FLAG_WIDE) ? 4 : 1;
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

            if (elem_ti && (type_is_array(elem_ti) || elem_ti->kind == TYPE_KIND_STRUCT || elem_ti->kind == TYPE_KIND_UNION || elem_ti->kind == TYPE_KIND_COMPLEX || type_is_vector(elem_ti) || (elem_ti->is_float128 && zc_f128_active(c)) || (elem_ti->is_decimal && elem_ti->dec_width == 128 && zc_dec_active(c)))) {
                /* Array element is an array (e.g. a[i] in a[i][j]) or a struct/union/complex (e.g. p[i][j] in p[i][j].x).
                 * In C, array expressions decay to pointers to their elements, and composite elements
                 * in lvalue/member contexts need the address directly without loading. */
                c->last_expr_is_float = 0;
                return addr_temp;
            }
            if (!elem_ti) {
                ZeroCCASTNode *ln = zero_cc_ast_get(arena, node->left);
                if (ln && ln->tag == NODE_IDENT) {
                    const ZeroCCType *zt = find_ident_zero_type(c, ln->s.str);
                    if (zt && zt->base && zero_cc_type_is_complex(zt->base)) {
                        c->last_expr_is_float = 0;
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

            ir_emit_asan_check(c, (uint32_t)addr_temp, (uint32_t)elem_size, 0);
            int result_temp = zc_alloc_temp(c);
            if (elem_ti && elem_ti->is_decimal && elem_ti->dec_width == 32 && zc_dec_active(c)) {
                /* _Decimal32 element: raw BID pattern load. */
                ir_emit_load_32(c, result_temp, addr_temp);
                c->last_expr_is_float = 0;
            } else if (is_elem_float) {
                if (elem_size == 4) {
                    ir_emit_vloadss(c, (uint32_t)result_temp, (uint32_t)addr_temp);
                } else {
                    ir_emit_vloadsd(c, (uint32_t)result_temp, (uint32_t)addr_temp);
                }
                c->last_expr_is_float = 1;
            } else if (elem_size == 16 || (elem_ti && elem_ti->kind == TYPE_KIND_INT128)) {
                ir_emit_load128(c, result_temp, addr_temp);
                c->last_expr_is_float = 0;
                c->last_expr_is_128 = 1;
            } else if (zc_target_is_32bit(c) &&
                       (elem_size == 8 || (elem_ti && elem_ti->kind == TYPE_KIND_LONG))) {
                ir_emit_load64(c, result_temp, addr_temp, 0);
                c->last_expr_is_float = 0;
                c->last_expr_is_64 = 1;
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
                c->last_expr_is_float = 0;
            }
            return result_temp;
        }

        case NODE_MEMBER: {
            if (c->lto_mode && c->lto_ctx) {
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
                        c->last_expr_is_float = 0;
                        c->last_expr_is_128 = 0;
                        c->last_expr_is_64 = (asz == 8);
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
            TypeInfo *member_ti = ast_node_get_typeinfo(c, node);
            /* C99 6.7.2.3: a complex member is an address-form value, just
             * like a complex local - consumers (__real__/__imag__, complex
             * arithmetic and assignment) load the two halves from the
             * address.  Loading it as a scalar here would read the real
             * part as the "value" and drop the imaginary half. */
            if (member_ti && member_ti->kind == TYPE_KIND_COMPLEX) {
                int cx_addr = zero_cc_lower_lvalue_addr(c, arena, ref);
                if (cx_addr != TEMP_NONE) return cx_addr;
            }
            /* A __float128 member (quad model) is an address-form value,
             * like a complex member. */
            if (member_ti && member_ti->is_float128 && zc_f128_active(c)) {
                int q_addr = zero_cc_lower_lvalue_addr(c, arena, ref);
                if (q_addr != TEMP_NONE) {
                    c->last_expr_is_float = 0;
                    return q_addr;
                }
            }
            if (member_ti && member_ti->is_decimal && member_ti->dec_width == 128 && zc_dec_active(c)) {
                /* A _Decimal128 member is an address-form value too. */
                int d_addr = zero_cc_lower_lvalue_addr(c, arena, ref);
                if (d_addr != TEMP_NONE) {
                    c->last_expr_is_float = 0;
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
                    c->last_expr_is_float = 0;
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
                        c->last_expr_is_float = 0;
                        return val_temp;
                    }
                    if (member_is_float) {
                        if (member_sz == 4) ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)multi_addr);
                        else ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)multi_addr);
                        c->last_expr_is_float = 1;
                        return val_temp;
                    }
                    if (member_is_wide_bf) {
                        ir_emit_load128(c, val_temp, multi_addr);
                    } else if (zc_target_is_32bit(c) && member_sz == 8) {
                        ir_emit_load64(c, val_temp, multi_addr, 0);
                        c->last_expr_is_64 = 1;
                    } else {
                        /* 64-bit load; the shared width-narrowing tail below
                         * fixes up sub-8-byte members. */
                        ir_emit_deref(c, val_temp, multi_addr);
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
                            c->last_expr_is_float = 1;
                            return val_temp;
                        }
                        if (member_is_array || member_is_struct) {
                            ir_emit_mov_reg(c, val_temp, gaddr2);
                            c->last_expr_is_float = 0;
                            return val_temp;
                        }
                        /* Plain scalar member: 64-bit deref, then fall through
                         * to the width-narrowing below (the struct layout may
                         * pack smaller members - e.g. `int a; float f;` - so
                         * the upper bytes of the load are not zero and an
                         * early return would leak them into the value). */
                        if (member_is_128) { ir_emit_load128(c, val_temp, gaddr2); c->last_expr_is_128 = 1; }
                        else if (member_is_wide_bf) ir_emit_load128(c, val_temp, gaddr2);
                        else if (zc_target_is_32bit(c) && member_sz == 8) {
                            ir_emit_load64(c, val_temp, gaddr2, 0);
                            c->last_expr_is_64 = 1;
                        } else ir_emit_deref(c, val_temp, gaddr2);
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
                        c->last_expr_is_float = 0;
                        return val_temp;
                    } else if (member_is_float) {
                        if (member_sz == 4) ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                        else ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                        c->last_expr_is_float = 1;
                        return val_temp;
                    } else {
                        if (member_is_128) { ir_emit_load128(c, val_temp, addr_temp); c->last_expr_is_128 = 1; }
                        else if (member_is_wide_bf) ir_emit_load128(c, val_temp, addr_temp);
                        else if (zc_target_is_32bit(c) && member_sz == 8) {
                            ir_emit_load64(c, val_temp, addr_temp, 0);
                            c->last_expr_is_64 = 1;
                        } else ir_emit_deref(c, val_temp, addr_temp);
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
                        c->last_expr_is_float = 0;
                        return val_temp;
                    } else if (member_is_float) {
                        if (member_sz == 4) ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                        else ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                        c->last_expr_is_float = 1;
                        return val_temp;
                    } else {
                        if (member_is_128) { ir_emit_load128(c, val_temp, addr_temp); c->last_expr_is_128 = 1; }
                        else if (member_is_wide_bf) ir_emit_load128(c, val_temp, addr_temp);
                        else if (zc_target_is_32bit(c) && member_sz == 8) {
                            ir_emit_load64(c, val_temp, addr_temp, 0);
                            c->last_expr_is_64 = 1;
                        } else ir_emit_deref(c, val_temp, addr_temp);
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
                                c->last_expr_is_float = 1;
                                return val_temp;
                            }
                            ir_emit_load(c, val_temp, BE(c)->fp_reg, slot_off);
                            if (member_ti) lower_extend_narrow(c, val_temp, member_ti);
                            c->last_expr_is_float = 0;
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
                        c->last_expr_is_float = 1;
                        return val_temp;
                    }
                    if (member_is_array || member_is_struct) {
                        ir_emit_lea(c, val_temp, BE(c)->fp_reg, total_offset);
                        c->last_expr_is_float = 0;
                        return val_temp;
                    } else if (member_is_128) {
                        int waddr = zc_alloc_temp(c);
                        ir_emit_lea(c, waddr, TEMP_NONE, total_offset);
                        ir_emit_load128(c, val_temp, waddr);
                        c->last_expr_is_128 = 1;
                    } else if (member_is_wide_bf) {
                        int waddr = zc_alloc_temp(c);
                        ir_emit_lea(c, waddr, TEMP_NONE, total_offset);
                        ir_emit_load128(c, val_temp, waddr);
                    } else if (zc_target_is_32bit(c) && member_sz == 8) {
                        int waddr = zc_alloc_temp(c);
                        ir_emit_lea(c, waddr, BE(c)->fp_reg, total_offset);
                        ir_emit_load64(c, val_temp, waddr, 0);
                        c->last_expr_is_64 = 1;
                    } else {
                        ir_emit_load(c, val_temp, BE(c)->fp_reg, total_offset);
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
                        c->last_expr_is_float = 0;
                        return val_temp;
                    } else if (member_is_float) {
                        if (member_sz == 4) ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                        else ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                        c->last_expr_is_float = 1;
                        return val_temp;
                    } else {
                        if (member_is_128) { ir_emit_load128(c, val_temp, addr_temp); c->last_expr_is_128 = 1; }
                        else if (member_is_wide_bf) ir_emit_load128(c, val_temp, addr_temp);
                        else if (zc_target_is_32bit(c) && member_sz == 8) {
                            ir_emit_load64(c, val_temp, addr_temp, 0);
                            c->last_expr_is_64 = 1;
                        } else ir_emit_deref(c, val_temp, addr_temp);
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
                    c->last_expr_is_float = 1;
                    return val_temp;
                }
                if (member_is_array || member_is_struct) {
                    ir_emit_lea(c, val_temp, BE(c)->fp_reg, total_offset);
                    c->last_expr_is_float = 0;
                    return val_temp;
                } else if (member_is_128) {
                    int waddr = zc_alloc_temp(c);
                    ir_emit_lea(c, waddr, TEMP_NONE, total_offset);
                    ir_emit_load128(c, val_temp, waddr);
                    c->last_expr_is_128 = 1;
                } else if (member_is_wide_bf) {
                    int waddr = zc_alloc_temp(c);
                    ir_emit_lea(c, waddr, TEMP_NONE, total_offset);
                    ir_emit_load128(c, val_temp, waddr);
                } else if (zc_target_is_32bit(c) && member_sz == 8) {
                    int waddr = zc_alloc_temp(c);
                    ir_emit_lea(c, waddr, BE(c)->fp_reg, total_offset);
                    ir_emit_load64(c, val_temp, waddr, 0);
                    c->last_expr_is_64 = 1;
                } else {
                    ir_emit_load(c, val_temp, BE(c)->fp_reg, total_offset);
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
                        c->current_stack_frame = (c->current_stack_frame + 15) & ~15;
                        c->current_stack_frame += 16;
                        int32_t spill_slot = c->current_stack_frame;
                        ir_emit_store(c, base_ptr, BE(c)->fp_reg, -spill_slot);
                        ir_emit_store(c, VREG_2, BE(c)->fp_reg, -(spill_slot - 8));
                        int struct_addr = zc_alloc_temp(c);
                        ir_emit_lea(c, struct_addr, BE(c)->fp_reg, -spill_slot);
                        base_ptr = struct_addr;
                    }
                }
                int addr_temp = base_ptr;
                if (member_offset != 0) {
                    /* Spill base_ptr to stack to avoid clobbering in addition */
                    c->current_stack_frame = (c->current_stack_frame + 7) & ~7;
                    c->current_stack_frame += 8;
                    int32_t bptr_off = c->current_stack_frame;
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
                    c->last_expr_is_float = 0;
                    return val_temp;
                } else if (member_is_float) {
                    if (member_sz == 4) ir_emit_vloadss(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                    else ir_emit_vloadsd(c, (uint32_t)val_temp, (uint32_t)addr_temp);
                    c->last_expr_is_float = 1;
                    return val_temp;
                } else {
                    if (member_is_128) { ir_emit_load128(c, val_temp, addr_temp); c->last_expr_is_128 = 1; }
                    else if (member_is_wide_bf) ir_emit_load128(c, val_temp, addr_temp);
                    else ir_emit_deref(c, val_temp, addr_temp);
                }
            }

            if (member_is_array || member_is_struct) {
                c->last_expr_is_float = 0;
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
                        c->last_expr_is_128 = 1;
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
                        c->last_expr_is_128 = 0;
                    }
                    c->last_expr_is_float = 0;
                    return val_temp;
                }

                /* scalar_storage_order("big-endian"): the stored unit
                 * bytes are big-endian - byte-swap the loaded unit into
                 * the value domain before the bit shift/mask. */
                if (sso_be) {
                    val_temp = zc_emit_unit_bswap(c, val_temp, sso_unit);
                }

                if (bit_offset > 0) {
                    int shift_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, shift_temp, (int32_t)bit_offset);
                    int shifted_temp = zc_alloc_temp(c);
                    ir_emit_shr(c, shifted_temp, val_temp, shift_temp);
                    val_temp = shifted_temp;
                }

                uint64_t mask = (bit_width >= 64) ? ~0ULL : ((1ULL << bit_width) - 1);
                int mask_temp = zc_alloc_temp(c);
                ir_emit_mov_imm(c, mask_temp, (int64_t)mask);
                int masked_temp = zc_alloc_temp(c);
                ir_emit_and(c, masked_temp, val_temp, mask_temp);
                val_temp = masked_temp;

                if (is_signed && bit_width > 0 && bit_width < 64) {
                    int64_t sign_bit = (int64_t)(1ULL << (bit_width - 1));
                    int sign_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, sign_temp, sign_bit);
                    int xor_temp = zc_alloc_temp(c);
                    ir_emit_xor(c, xor_temp, val_temp, sign_temp);
                    int ext_temp = zc_alloc_temp(c);
                    ir_emit_sub(c, ext_temp, xor_temp, sign_temp);
                    val_temp = ext_temp;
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
                    c->last_expr_is_64 = 1;
                }
            }

            c->last_expr_is_float = 0;
            return val_temp;
        }

        case NODE_CALL:
            return lower_expr_call(c, arena, node);

        default:
            return TEMP_NONE;
    }
}

