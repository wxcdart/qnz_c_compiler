/* AST Lowering - precision-aware bit-field result reduction (Sprint 933,
 * split from binop.c for SIZ001) */

#include <string.h>
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/ir_emit_inline.h"

/* Sprint 933: precision-aware bit-field result reduction.
 *
 * A bit-field type has the field width as its precision (GCC model):
 * an arithmetic/bitwise operation whose common type is that bit-field
 * type wraps the result to the width (signed fields sign-extend).
 * The common type is the bit-field type only when the other operand
 * converts to it: a plain operand whose precision is at least the
 * field width (e.g. `unsigned long long` against a 33-bit field)
 * makes the common type the plain type, so NO reduction happens
 * (`big + s.bf` keeps the full sum, while `s.bf + s.pad` with an int
 * pad reduces).  Between two bit-fields the wider field wins; equal
 * width and signedness from different members keeps the plain common
 * type, the same member reduces, and mixed signedness picks the
 * unsigned field.  Unary -/~ and shifts reduce to the operand/left
 * field type (the shift count's precision is irrelevant).  Fields
 * that integer-promote (width <= 32) never reduce: the arithmetic
 * already happens on plain int/unsigned int.
 *
 * `other_is_operand` is false for unary/shift calls, where right_ref
 * is absent or is the shift count. */
struct ZcBFKey { const char *st_name; int32_t offset; uint8_t width; bool signed_; };

/* Extract the bit-field key of an operand: a bit-field member, through
 * comma and through a ternary whose other arm converts to the field
 * type (its result type is then the bit-field type).  Width 0 when
 * the operand is not bit-field-typed. */
static void zc_bf_extract_key(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                              ASTRef ref, struct ZcBFKey *key, int depth) {
    key->st_name = NULL;
    key->offset = 0;
    key->width = 0;
    key->signed_ = false;
    if (ref == AST_NULL || depth > 8) return;
    ZeroCCASTNode *op = zero_cc_ast_get(arena, ref);
    if (!op) return;
    if (op->tag == NODE_COMMA) {
        zc_bf_extract_key(c, arena, op->right, key, depth + 1);
        return;
    }
    if (op->tag == NODE_TERNARY) {
        struct ZcBFKey a, b;
        zc_bf_extract_key(c, arena, op->right, &a, depth + 1);
        zc_bf_extract_key(c, arena, (ASTRef)op->aux.alt, &b, depth + 1);
        if (a.width && b.width) {
            if (a.width == b.width && a.signed_ == b.signed_) *key = a;
            return;
        }
        if (a.width || b.width) {
            struct ZcBFKey *bf = a.width ? &a : &b;
            ASTRef other = a.width ? (ASTRef)op->aux.alt : op->right;
            int other_unsigned = 0;
            int other_bytes = zero_cc_expr_int_info(c, arena, other,
                                                    &other_unsigned);
            if (other_bytes * 8 < bf->width) *key = *bf;
        }
        return;
    }
    if (op->tag != NODE_MEMBER || !(op->flags & NODE_MEMBER_IS_BITFIELD)) return;
    key->width = (uint8_t)((op->aux.step >> 8) & 0xFF);
    key->signed_ = ((op->aux.step >> 16) & 1) != 0;
    key->offset = (int32_t)op->aux.alt;
    ZeroCCASTNode *base = zero_cc_ast_get(arena, op->left);
    const ZeroCCType *bt = NULL;
    if (base && base->tag == NODE_IDENT) {
        ZeroCCSym *bs = zero_cc_find_local(c, base->s.str);
        ZeroCCGlobalVar *bg = bs ? NULL : find_global_var(c, base->s.str);
        const ZeroCCType *raw = bs ? &bs->type : (bg ? &bg->type : NULL);
        if (raw) bt = (raw->tag == TYPE_PTR) ? raw->base : raw;
    }
    /* *p / p->bf: the pointee struct type is not recoverable here;
     * st_name stays NULL, which only blocks the same-member test. */
    if (bt && (bt->tag == TYPE_STRUCT || bt->tag == TYPE_UNION))
        key->st_name = bt->struct_name;
}

static bool zc_bf_reduce_decide(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                ASTRef left_ref, ASTRef right_ref,
                                bool other_is_operand,
                                uint8_t *width_out, bool *signed_out) {
    struct ZcBFKey k[2];
    zc_bf_extract_key(c, arena, left_ref, &k[0], 0);
    zc_bf_extract_key(c, arena, right_ref, &k[1], 0);
    bool l_bf = k[0].width != 0, r_bf = k[1].width != 0;
    int use_side = -1;
    if (l_bf && r_bf) {
        bool same_member = k[0].st_name && k[1].st_name &&
            k[0].st_name[0] && k[0].offset == k[1].offset &&
            strcmp(k[0].st_name, k[1].st_name) == 0 &&
            k[0].width == k[1].width && k[0].signed_ == k[1].signed_;
        if (same_member) use_side = 0;
        else if (k[0].width != k[1].width)
            use_side = (k[0].width > k[1].width) ? 0 : 1;
        else if (k[0].signed_ != k[1].signed_)
            use_side = k[0].signed_ ? 1 : 0;
        /* Equal width + signedness, different members: plain common
         * type, no reduction. */
    } else if (l_bf || r_bf) {
        use_side = l_bf ? 0 : 1;
        if (other_is_operand) {
            ASTRef other = l_bf ? right_ref : left_ref;
            if (other != AST_NULL) {
                int other_unsigned = 0;
                int other_bytes = zero_cc_expr_int_info(c, arena, other,
                                                        &other_unsigned);
                if (other_bytes * 8 >= k[use_side].width) return false;
            }
        }
    }
    if (use_side < 0) return false;
    *width_out = k[use_side].width;
    *signed_out = k[use_side].signed_;
    return *width_out > 32;
}

int zc_binop_bitfield_reduce(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                             ASTRef left_ref, ASTRef right_ref, int result_temp,
                             bool other_is_operand) {
    uint8_t bit_width;
    bool is_signed;
    if (!zc_bf_reduce_decide(c, arena, left_ref, right_ref, other_is_operand,
                             &bit_width, &is_signed))
        return result_temp;
    if (bit_width >= 64) return result_temp; /* full-width pattern */
    uint64_t mask = (1ULL << bit_width) - 1;
    int mask_t = zc_alloc_temp(c);
    ir_emit_mov_imm(c, mask_t, (int64_t)mask);
    int red = zc_alloc_temp(c);
    ir_emit_and(c, red, result_temp, mask_t);
    result_temp = red;
    if (is_signed) {
        int64_t sign_bit = (int64_t)(1ULL << (bit_width - 1));
        int sign_t = zc_alloc_temp(c);
        ir_emit_mov_imm(c, sign_t, sign_bit);
        int x = zc_alloc_temp(c);
        ir_emit_xor(c, x, result_temp, sign_t);
        int e = zc_alloc_temp(c);
        ir_emit_sub(c, e, x, sign_t);
        result_temp = e;
    }
    return result_temp;
}

/* GPR64-pair result on a 32-bit target (declared long long field). */
int zc_bitfield_reduce64(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                         ASTRef left_ref, ASTRef right_ref, int result_temp,
                         bool other_is_operand) {
    uint8_t bit_width;
    bool is_signed;
    if (!zc_bf_reduce_decide(c, arena, left_ref, right_ref, other_is_operand,
                             &bit_width, &is_signed))
        return result_temp;
    if (bit_width >= 64) return result_temp;
    int mask_t = zc_alloc_temp(c);
    ir_emit_mov64_imm(c, mask_t, (int64_t)((1ULL << bit_width) - 1));
    int red = zc_alloc_temp(c);
    ir_emit_and64(c, red, result_temp, mask_t);
    result_temp = red;
    if (is_signed) {
        int sign_t = zc_alloc_temp(c);
        ir_emit_mov64_imm(c, sign_t, (int64_t)(1ULL << (bit_width - 1)));
        int x = zc_alloc_temp(c);
        ir_emit_xor64(c, x, result_temp, sign_t);
        int e = zc_alloc_temp(c);
        ir_emit_sub64(c, e, x, sign_t);
        result_temp = e;
    }
    return result_temp;
}

/* GPR128 result (declared __int128 field, width up to 128). */
int zc_bitfield_reduce128(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                          ASTRef left_ref, ASTRef right_ref, int result_temp,
                          bool other_is_operand) {
    uint8_t bit_width;
    bool is_signed;
    if (!zc_bf_reduce_decide(c, arena, left_ref, right_ref, other_is_operand,
                             &bit_width, &is_signed))
        return result_temp;
    if (bit_width >= 128) return result_temp;
    uint64_t mask_lo = bit_width >= 64 ? ~0ULL : ((1ULL << bit_width) - 1);
    uint64_t mask_hi = bit_width <= 64 ? 0
                       : ((1ULL << (bit_width - 64)) - 1);
    int mlo = zc_alloc_temp(c); ir_emit_mov_imm(c, mlo, (int64_t)mask_lo);
    int mhi = zc_alloc_temp(c); ir_emit_mov_imm(c, mhi, (int64_t)mask_hi);
    int mask = zc_alloc_temp(c); ir_emit_mk128(c, mask, mlo, mhi);
    int red = zc_alloc_temp(c);
    ir_emit_and128(c, red, result_temp, mask);
    result_temp = red;
    if (is_signed) {
        uint64_t sign_lo = bit_width <= 64 ? (1ULL << (bit_width - 1)) : 0;
        uint64_t sign_hi = bit_width > 64 ? (1ULL << (bit_width - 65)) : 0;
        int slo = zc_alloc_temp(c); ir_emit_mov_imm(c, slo, (int64_t)sign_lo);
        int shi = zc_alloc_temp(c); ir_emit_mov_imm(c, shi, (int64_t)sign_hi);
        int sign = zc_alloc_temp(c); ir_emit_mk128(c, sign, slo, shi);
        int x = zc_alloc_temp(c);
        ir_emit_xor128(c, x, result_temp, sign);
        int e = zc_alloc_temp(c);
        ir_emit_sub128(c, e, x, sign);
        result_temp = e;
    }
    c->expr.is_128 = 1;
    return result_temp;
}

/* Address-form __int128 result on a 32-bit target: mask/sign-extend
 * the four little-endian words in the fresh result slot in place. */
int zc_bitfield_reduce128_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                               ASTRef left_ref, ASTRef right_ref, int addr_temp,
                               bool other_is_operand) {
    uint8_t bit_width;
    bool is_signed;
    if (!zc_bf_reduce_decide(c, arena, left_ref, right_ref, other_is_operand,
                             &bit_width, &is_signed))
        return addr_temp;
    if (bit_width >= 128) return addr_temp;
    int w[4];
    for (int i = 0; i < 4; i++) {
        int a = addr_temp;
        if (i > 0) {
            int o = zc_alloc_temp(c); ir_emit_mov_imm(c, o, i * 4);
            a = zc_alloc_temp(c); ir_emit_add(c, a, addr_temp, o);
        }
        w[i] = zc_alloc_temp(c);
        ir_emit_load_32(c, w[i], a);
    }
    int sign_fill = -1;
    if (is_signed) {
        int wi = (bit_width - 1) / 32;
        int up = zc_alloc_temp(c);
        ir_emit_mov_imm(c, up, 31 - (bit_width - 1) % 32);
        int topped = zc_alloc_temp(c);
        ir_emit_shl(c, topped, w[wi], up);
        int down = zc_alloc_temp(c);
        ir_emit_mov_imm(c, down, 31);
        sign_fill = zc_alloc_temp(c);
        ir_emit_sar(c, sign_fill, topped, down);
    }
    for (int i = 0; i < 4; i++) {
        int bits = (int)bit_width - i * 32;
        if (bits <= 0) {
            if (is_signed) w[i] = sign_fill;
            else { w[i] = zc_alloc_temp(c); ir_emit_mov_imm(c, w[i], 0); }
        } else if (bits < 32) {
            uint32_t mask = (1u << bits) - 1u;
            int m = zc_alloc_temp(c); ir_emit_mov_imm(c, m, (int64_t)mask);
            int masked = zc_alloc_temp(c);
            ir_emit_and(c, masked, w[i], m);
            w[i] = masked;
            if (is_signed) {
                int nm = zc_alloc_temp(c);
                ir_emit_mov_imm(c, nm, (int64_t)(uint64_t)~mask);
                int fill = zc_alloc_temp(c);
                ir_emit_and(c, fill, sign_fill, nm);
                int joined = zc_alloc_temp(c);
                ir_emit_or(c, joined, w[i], fill);
                w[i] = joined;
            }
        }
        int a = addr_temp;
        if (i > 0) {
            int o = zc_alloc_temp(c); ir_emit_mov_imm(c, o, i * 4);
            a = zc_alloc_temp(c); ir_emit_add(c, a, addr_temp, o);
        }
        ir_emit_store_32(c, w[i], a);
    }
    c->expr.is_128 = 1;
    return addr_temp;
}

