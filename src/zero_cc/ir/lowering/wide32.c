/* AST Lowering - 32-bit targets: integer <-> floating conversions that do not
 * fit one 4-byte word (unsigned int, long long, unsigned long long).
 *
 * cvtsi2sd / cvttsd2si move ONE signed word on riscv32 and aarch32, so a
 * 64-bit value (a lo,hi pair temp) and an unsigned 32-bit value both need a
 * composed sequence. All of it uses only word ops, branches and double ops,
 * so no backend changes are needed. Results match gcc for in-range values;
 * out-of-range float -> int stays undefined as in C. */

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/isa/isa_backend.h"

static int w32_fconst(ZeroCCCompiler *c, double v) {
    int t = zc_alloc_temp(c);
    ir_emit_fmov_imm(c, (uint32_t)t, (int64_t)zc_rodata_double_offset(c, v));
    return t;
}

/* unsigned 32-bit word -> double: cvtsi2sd reads it as signed, so add 2^32
 * back when the top bit was set. */
static int w32_u32_to_fp(ZeroCCCompiler *c, int word) {
    int d = zc_alloc_temp(c);
    ir_emit_cvtsi2sd(c, (uint32_t)d, (uint32_t)word);
    int zero = zc_alloc_temp(c);
    ir_emit_mov_imm(c, zero, 0);
    int neg = zc_alloc_temp(c);
    ir_emit_cmp(c, word, zero);
    ir_emit_cond_set(c, neg, CC_LT);
    uint16_t done = c->ir.next_label++;
    ir_emit_je(c, (uint32_t)neg, done);
    int two32 = w32_fconst(c, 4294967296.0);
    int sum = zc_alloc_temp(c);
    ir_emit_fadd(c, (uint32_t)sum, (uint32_t)d, (uint32_t)two32);
    ir_emit_fmov(c, (uint32_t)d, (uint32_t)sum);
    ir_emit_label(c, done);
    return d;
}

int zc_wide32_int_to_fp(ZeroCCCompiler *c, int src, const TypeInfo *src_ti) {
    size_t sz = src_ti ? type_size(src_ti) : (c->expr.is_64 ? 8 : 4);
    bool uns = src_ti && (type_is_unsigned(src_ti) || src_ti->kind == TYPE_KIND_POINTER);
    int res;
    if (sz == 8) {
        int lo = zc_alloc_temp(c), hi = zc_alloc_temp(c);
        ir_emit_trunc64_32(c, lo, src);
        ir_emit_hi64(c, hi, src);
        int dlo = w32_u32_to_fp(c, lo);
        int dhi;
        if (uns) {
            dhi = w32_u32_to_fp(c, hi);
        } else {
            dhi = zc_alloc_temp(c);
            ir_emit_cvtsi2sd(c, (uint32_t)dhi, (uint32_t)hi);
        }
        int two32 = w32_fconst(c, 4294967296.0);
        int scaled = zc_alloc_temp(c);
        ir_emit_fmul(c, (uint32_t)scaled, (uint32_t)dhi, (uint32_t)two32);
        res = zc_alloc_temp(c);
        ir_emit_fadd(c, (uint32_t)res, (uint32_t)scaled, (uint32_t)dlo);
    } else if (sz == 4 && uns) {
        res = w32_u32_to_fp(c, src);
    } else {
        res = zc_alloc_temp(c);
        ir_emit_cvtsi2sd(c, (uint32_t)res, (uint32_t)src);
    }
    c->expr.is_float = 1;
    c->expr.is_64 = 0;
    return res;
}

/* 32-bit targets convert to a register pair or an unsigned word in
 * software; cvttsd2si alone only yields a signed word there. */
int zc_emit_fp_to_int(ZeroCCCompiler *c, int d, size_t size, bool is_unsigned) {
    if (zc_target_is_32bit(c) && size == 8) {
        int wide = zc_wide32_fp_to_i64(c, d);
        c->expr.is_64 = 1;
        return wide;
    }
    if (zc_target_is_32bit(c) && size == 4 && is_unsigned) return zc_wide32_fp_to_u32(c, d);
    int r = zc_alloc_temp(c);
    ir_emit_cvttsd2si(c, (uint32_t)r, (uint32_t)d);
    return r;
}

/* double in [0, 2^32) -> unsigned 32-bit word (truncating). cvttsd2si
 * saturates at 2^31, so the upper half is converted after subtracting 2^31
 * and the top bit is restored with xor. */
int zc_wide32_fp_to_u32(ZeroCCCompiler *c, int d) {
    int half = w32_fconst(c, 2147483648.0);
    int lo = zc_alloc_temp(c);
    ir_emit_cvttsd2si(c, (uint32_t)lo, (uint32_t)d);
    int ge = zc_alloc_temp(c);
    ir_emit_cmp(c, d, half);
    ir_emit_cond_set(c, ge, CC_GE);
    int res = zc_alloc_temp(c);
    ir_emit_mov_reg(c, res, lo);
    uint16_t done = c->ir.next_label++;
    ir_emit_je(c, (uint32_t)ge, done);
    int sub = zc_alloc_temp(c);
    ir_emit_fsub(c, (uint32_t)sub, (uint32_t)d, (uint32_t)half);
    int t = zc_alloc_temp(c);
    ir_emit_cvttsd2si(c, (uint32_t)t, (uint32_t)sub);
    int bit = zc_alloc_temp(c);
    ir_emit_mov_imm(c, bit, (int64_t)0x80000000u);
    ir_emit_xor(c, res, t, bit);
    ir_emit_label(c, done);
    return res;
}

/* double -> 64-bit integer pair (truncating toward zero). Works on |d| so
 * the split is a plain floor: q = trunc(|d| / 2^32), r = |d| - q * 2^32, both
 * exact in a double. A negative d negates the pair at the end. */
int zc_wide32_fp_to_i64(ZeroCCCompiler *c, int d) {
    int zero = w32_fconst(c, 0.0);
    int neg = zc_alloc_temp(c);
    ir_emit_cmp(c, d, zero);
    ir_emit_cond_set(c, neg, CC_LT);
    int a = zc_alloc_temp(c);
    ir_emit_fmov(c, (uint32_t)a, (uint32_t)d);
    uint16_t pos = c->ir.next_label++;
    ir_emit_je(c, (uint32_t)neg, pos);
    int na = zc_alloc_temp(c);
    ir_emit_fsub(c, (uint32_t)na, (uint32_t)zero, (uint32_t)d);
    ir_emit_fmov(c, (uint32_t)a, (uint32_t)na);
    ir_emit_label(c, pos);
    int inv32 = w32_fconst(c, 1.0 / 4294967296.0);
    int sc = zc_alloc_temp(c);
    ir_emit_fmul(c, (uint32_t)sc, (uint32_t)a, (uint32_t)inv32);
    int q = zc_wide32_fp_to_u32(c, sc);
    int qd = w32_u32_to_fp(c, q);
    int two32 = w32_fconst(c, 4294967296.0);
    int qs = zc_alloc_temp(c);
    ir_emit_fmul(c, (uint32_t)qs, (uint32_t)qd, (uint32_t)two32);
    int r = zc_alloc_temp(c);
    ir_emit_fsub(c, (uint32_t)r, (uint32_t)a, (uint32_t)qs);
    int lo = zc_wide32_fp_to_u32(c, r);
    int res = zc_alloc_temp(c);
    ir_emit_mk64(c, res, lo, q);
    uint16_t done = c->ir.next_label++;
    ir_emit_je(c, (uint32_t)neg, done);
    int nres = zc_alloc_temp(c);
    ir_emit_neg64(c, nres, res);
    ir_emit_mov64(c, res, nres);
    ir_emit_label(c, done);
    c->expr.is_float = 0;
    c->expr.is_64 = 1;
    return res;
}

/* ---- Sprint 716: __int128 address-form value model on 32-bit targets ----
 * A 128-bit value temp holds the ADDRESS of a 16-byte object (little-endian
 * words w0..w3). Producers materialize into a fresh stack slot; consumers
 * load the words. This replaces the GPR128 pair path, whose emitters do not
 * exist on AArch32 (NULL vtable entries) and are inherited 64-bit encodings
 * on RISC-V32 (SIGILL). */

static int w32_addr_off(ZeroCCCompiler *c, int addr, int off) {
    if (off == 0) return addr;
    int t = zc_alloc_temp(c);
    int imm = zc_alloc_temp(c);
    ir_emit_mov_imm(c, imm, off);
    ir_emit_add(c, t, addr, imm);
    return t;
}

static void w32_i128_load_words(ZeroCCCompiler *c, int addr, int w[4]) {
    for (int i = 0; i < 4; i++) {
        w[i] = zc_alloc_temp(c);
        ir_emit_load_32(c, (uint32_t)w[i], (uint32_t)w32_addr_off(c, addr, i * 4));
    }
}

static void w32_i128_store_words(ZeroCCCompiler *c, int addr, const int w[4]) {
    for (int i = 0; i < 4; i++)
        ir_emit_store_32(c, (uint32_t)w[i], (uint32_t)w32_addr_off(c, addr, i * 4));
}

int zc_w32_i128_slot(ZeroCCCompiler *c) {
    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
    c->loc.stack_frame += 16;
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
    return addr;
}

void zc_w32_i128_copy(ZeroCCCompiler *c, int dst, int src) {
    int w[4];
    w32_i128_load_words(c, src, w);
    w32_i128_store_words(c, dst, w);
}

int zc_w32_i128_from_scalar(ZeroCCCompiler *c, int src, bool src_is64, bool src_unsigned) {
    int slot = zc_w32_i128_slot(c);
    int w[4];
    if (src_is64) {
        w[0] = zc_alloc_temp(c); ir_emit_trunc64_32(c, w[0], src);
        w[1] = zc_alloc_temp(c); ir_emit_hi64(c, w[1], src);
    } else {
        w[0] = src;
        if (src_unsigned) {
            w[1] = zc_alloc_temp(c); ir_emit_mov_imm(c, w[1], 0);
        } else {
            int imm = zc_alloc_temp(c); ir_emit_mov_imm(c, imm, 31);
            w[1] = zc_alloc_temp(c); ir_emit_sar(c, w[1], src, imm);
        }
    }
    if (src_unsigned) {
        w[2] = zc_alloc_temp(c); ir_emit_mov_imm(c, w[2], 0);
        w[3] = w[2];
    } else {
        int imm = zc_alloc_temp(c); ir_emit_mov_imm(c, imm, 31);
        w[2] = zc_alloc_temp(c); ir_emit_sar(c, w[2], w[1], imm);
        w[3] = w[2];
    }
    w32_i128_store_words(c, slot, w);
    c->expr.is_128 = 1;
    c->expr.is_float = 0;
    return slot;
}

static int w32_imm(ZeroCCCompiler *c, int64_t v) {
    int t = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t, v);
    return t;
}

/* carry out of a + b (unsigned) */
static int w32_add_carry(ZeroCCCompiler *c, int sum, int a) {
    int carry = zc_alloc_temp(c);
    ir_emit_cmp(c, sum, a);
    ir_emit_cond_set(c, carry, CC_FLT_LT);
    return carry;
}

static void w32_i128_add_words(ZeroCCCompiler *c, const int a[4], const int b[4], int r[4], bool subtract) {
    int carry = w32_imm(c, subtract ? 1 : 0);
    for (int i = 0; i < 4; i++) {
        int bi = b[i];
        if (subtract) { bi = zc_alloc_temp(c); ir_emit_not(c, bi, b[i]); }
        int s = zc_alloc_temp(c);
        ir_emit_add(c, s, a[i], bi);
        int c1 = w32_add_carry(c, s, a[i]);
        r[i] = zc_alloc_temp(c);
        ir_emit_add(c, r[i], s, carry);
        int c2 = w32_add_carry(c, r[i], s);
        carry = zc_alloc_temp(c);
        ir_emit_or(c, carry, c1, c2);
    }
}

static int w32_cmp_bool(ZeroCCCompiler *c, int a, int b, int cc) {
    int t = zc_alloc_temp(c);
    ir_emit_cmp(c, a, b);
    ir_emit_cond_set(c, t, cc);
    return t;
}

int zc_w32_i128_binop(ZeroCCCompiler *c, uint32_t op, int l, int r, bool unsigned_) {
    int a[4], b[4], res[4];
    w32_i128_load_words(c, l, a);
    w32_i128_load_words(c, r, b);
    bool cmp = (op == TK_EQ || op == TK_NE || op == TK_LT || op == TK_LE ||
                op == TK_GT || op == TK_GE);
    if (cmp) {
        /* Lexicographic word compare; top word signed unless unsigned. */
        int eq = w32_imm(c, 1);
        int lt = w32_imm(c, 0);
        for (int i = 3; i >= 0; i--) {
            int cc = (i == 3 && !unsigned_) ? CC_LT : CC_FLT_LT;
            int wlt = w32_cmp_bool(c, a[i], b[i], cc);
            int weq = w32_cmp_bool(c, a[i], b[i], CC_EQ);
            int take = zc_alloc_temp(c); ir_emit_and(c, take, eq, wlt);
            int nlt = zc_alloc_temp(c); ir_emit_or(c, nlt, lt, take);
            lt = nlt;
            int neq = zc_alloc_temp(c); ir_emit_and(c, neq, eq, weq);
            eq = neq;
        }
        c->expr.is_128 = 0;
        c->expr.is_float = 0;
        switch (op) {
            case TK_EQ: return eq;
            case TK_NE: { int t = zc_alloc_temp(c); ir_emit_xor(c, t, eq, w32_imm(c, 1)); return t; }
            case TK_LT: return lt;
            case TK_GE: { int t = zc_alloc_temp(c); ir_emit_xor(c, t, lt, w32_imm(c, 1)); return t; }
            case TK_LE: { int t = zc_alloc_temp(c); ir_emit_or(c, t, lt, eq); return t; }
            default: { /* GT: not lt and not eq */
                int t = zc_alloc_temp(c); ir_emit_or(c, t, lt, eq);
                int u = zc_alloc_temp(c); ir_emit_xor(c, u, t, w32_imm(c, 1)); return u;
            }
        }
    }
    switch (op) {
        case TK_PLUS: w32_i128_add_words(c, a, b, res, false); break;
        case TK_MINUS: w32_i128_add_words(c, a, b, res, true); break;
        case TK_AMP: case TK_PIPE: case TK_CARET:
            for (int i = 0; i < 4; i++) {
                res[i] = zc_alloc_temp(c);
                if (op == TK_AMP) ir_emit_and(c, res[i], a[i], b[i]);
                else if (op == TK_PIPE) ir_emit_or(c, res[i], a[i], b[i]);
                else ir_emit_xor(c, res[i], a[i], b[i]);
            }
            break;
        case TK_STAR: {
            /* Low 128 bits via 16-bit limbs and word ops only. The pair64
             * mul64/add64 sequence miscompiled here on RISC-V32 (extra
             * column carry), so keep every intermediate in one word. */
            int slot = zc_w32_i128_slot(c);
            int zero = w32_imm(c, 0);
            int zw[4] = {zero, zero, zero, zero};
            w32_i128_store_words(c, slot, zw);
            for (int i = 0; i < 8; i++) {
                int la = zc_alloc_temp(c);
                ir_emit_load_16(c, (uint32_t)la, (uint32_t)w32_addr_off(c, l, i * 2));
                for (int j = 0; j + i < 8; j++) {
                    int lb = zc_alloc_temp(c);
                    ir_emit_load_16(c, (uint32_t)lb, (uint32_t)w32_addr_off(c, r, j * 2));
                    int carry = zc_alloc_temp(c);
                    ir_emit_mul(c, (uint32_t)carry, (uint32_t)la, (uint32_t)lb);
                    for (int pos = i + j; pos < 8; pos++) {
                        int limb = zc_alloc_temp(c);
                        ir_emit_load_16(c, (uint32_t)limb,
                                        (uint32_t)w32_addr_off(c, slot, pos * 2));
                        int low = zc_alloc_temp(c);
                        ir_emit_and(c, low, carry, w32_imm(c, 0xffff));
                        int sum = zc_alloc_temp(c);
                        ir_emit_add(c, sum, limb, low);
                        ir_emit_store_16(c, (uint32_t)sum,
                                         (uint32_t)w32_addr_off(c, slot, pos * 2));
                        int hi = zc_alloc_temp(c);
                        ir_emit_shr(c, hi, carry, w32_imm(c, 16));
                        int sum_hi = zc_alloc_temp(c);
                        ir_emit_shr(c, sum_hi, sum, w32_imm(c, 16));
                        int ncarry = zc_alloc_temp(c);
                        ir_emit_add(c, ncarry, hi, sum_hi);
                        carry = ncarry;
                    }
                }
            }
            c->expr.is_128 = 1;
            c->expr.is_float = 0;
            return slot;
        }
        default:
            return TEMP_NONE;
    }
    int slot = zc_w32_i128_slot(c);
    w32_i128_store_words(c, slot, res);
    c->expr.is_128 = 1;
    c->expr.is_float = 0;
    return slot;
}

/* Shift by a runtime count temp (already masked semantics are C UB out of
 * range; counts >= 128 saturate like the 64-bit pair shifts). */
int zc_w32_i128_shift(ZeroCCCompiler *c, uint32_t op, int l, int count, bool unsigned_) {
    int a[4];
    w32_i128_load_words(c, l, a);
    int slot = zc_w32_i128_slot(c);
    int zero = w32_imm(c, 0);
    /* Normalize count: word shift ws = count >> 5 (cap 4), bit shift bs. */
    int ws = zc_alloc_temp(c);
    ir_emit_shr(c, ws, count, w32_imm(c, 5));
    int bs = zc_alloc_temp(c);
    ir_emit_and(c, bs, count, w32_imm(c, 31));
    int fill = zero;
    if (op == TK_SHR && !unsigned_) {
        fill = zc_alloc_temp(c);
        ir_emit_sar(c, fill, a[3], w32_imm(c, 31));
    }
    /* Result words selected by ws via branch chain; bit-shift within. */
    int res[4];
    for (int i = 0; i < 4; i++) { res[i] = zc_alloc_temp(c); ir_emit_mov_reg(c, res[i], fill); }
    uint16_t done = c->ir.next_label++;
    for (int wshift = 0; wshift < 4; wshift++) {
        int is_ws = w32_cmp_bool(c, ws, w32_imm(c, wshift), CC_EQ);
        uint16_t next = c->ir.next_label++;
        ir_emit_je(c, (uint32_t)is_ws, next);
        for (int i = 0; i < 4; i++) {
            int src_i = (op == TK_SHL) ? i - wshift : i + wshift;
            int lo_part, hi_part;
            if (src_i < 0 || src_i > 3) {
                lo_part = fill;
            } else if (op == TK_SHL) {
                lo_part = zc_alloc_temp(c); ir_emit_shl(c, lo_part, a[src_i], bs);
                if (src_i > 0) {
                    int inv = zc_alloc_temp(c);
                    ir_emit_sub(c, inv, w32_imm(c, 32), bs);
                    int carry_in = zc_alloc_temp(c);
                    ir_emit_shr(c, carry_in, a[src_i - 1], inv);
                    /* bs == 0 -> inv == 32, hardware masks to 0: mask carry */
                    int bs_nz = w32_cmp_bool(c, bs, zero, CC_NE);
                    int neg_mask = zc_alloc_temp(c); ir_emit_neg(c, neg_mask, bs_nz);
                    int masked = zc_alloc_temp(c); ir_emit_and(c, masked, carry_in, neg_mask);
                    int merged = zc_alloc_temp(c); ir_emit_or(c, merged, lo_part, masked);
                    lo_part = merged;
                }
            } else {
                lo_part = zc_alloc_temp(c);
                if (!unsigned_ && src_i == 3) ir_emit_sar(c, lo_part, a[src_i], bs);
                else ir_emit_shr(c, lo_part, a[src_i], bs);
                hi_part = (src_i < 3) ? a[src_i + 1] : fill;
                int inv = zc_alloc_temp(c);
                ir_emit_sub(c, inv, w32_imm(c, 32), bs);
                int carry_in = zc_alloc_temp(c);
                ir_emit_shl(c, carry_in, hi_part, inv);
                int bs_nz = w32_cmp_bool(c, bs, zero, CC_NE);
                int neg_mask = zc_alloc_temp(c); ir_emit_neg(c, neg_mask, bs_nz);
                int masked = zc_alloc_temp(c); ir_emit_and(c, masked, carry_in, neg_mask);
                int merged = zc_alloc_temp(c); ir_emit_or(c, merged, lo_part, masked);
                lo_part = merged;
            }
            ir_emit_mov_reg(c, res[i], lo_part);
        }
        ir_emit_jmp(c, done);
        ir_emit_label(c, next);
    }
    ir_emit_label(c, done);
    w32_i128_store_words(c, slot, res);
    c->expr.is_128 = 1;
    c->expr.is_float = 0;
    return slot;
}

int zc_w32_i128_unop(ZeroCCCompiler *c, uint32_t op, int a_addr) {
    int a[4], res[4];
    w32_i128_load_words(c, a_addr, a);
    if (op == TK_TILDE) {
        for (int i = 0; i < 4; i++) { res[i] = zc_alloc_temp(c); ir_emit_not(c, res[i], a[i]); }
    } else { /* TK_MINUS */
        int zero_words[4] = {w32_imm(c, 0), 0, 0, 0};
        zero_words[1] = zero_words[2] = zero_words[3] = zero_words[0];
        w32_i128_add_words(c, zero_words, a, res, true);
    }
    int slot = zc_w32_i128_slot(c);
    w32_i128_store_words(c, slot, res);
    c->expr.is_128 = 1;
    c->expr.is_float = 0;
    return slot;
}

/* Sprint 809: 128-bit div/mod on 32-bit targets via the zero_rt helper
 * zc_divmod128_w32 (address-form operands/result, like the Sprint 769
 * FP conversion). Before this, binop lowering returned TEMP_NONE for
 * div/mod and the generic path reinterpreted the object addresses as
 * scalar values, segfaulting on AArch32/RISC-V32. */
static void zc_w32_i128_divmod_into(ZeroCCCompiler *c, uint32_t op, int l, int r,
                            bool unsigned_, int dst) {
    int fl = w32_imm(c, (unsigned_ ? 1 : 0) | (op == TK_PERCENT ? 2 : 0));
    int at[4] = {l, r, fl, dst};
    zc_emit_rt_call_4int(c, "zc_divmod128_w32", at);
}

int zc_w32_i128_divmod(ZeroCCCompiler *c, uint32_t op, int l, int r,
                       bool unsigned_) {
    int slot = zc_w32_i128_slot(c);
    zc_w32_i128_divmod_into(c, op, l, r, unsigned_, slot);
    c->expr.is_128 = 1;
    c->expr.is_float = 0;
    return slot;
}

/* A scalar broadcast must not enter the scalar fast paths. Both inputs
 * and the output are lane addresses for the existing ILP32 runtime ABI. */
int zc_lower_w32_i128_vec_divmod(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                 ZeroCCASTNode *node, const TypeInfo *result_type) {
    uint32_t op = node->aux.op;
    if (!zc_target_is_32bit(c) || (op != TK_SLASH && op != TK_PERCENT) ||
        !type_is_vector(result_type)) return TEMP_NONE;
    const TypeInfo *elem = result_type->details.array.base;
    size_t size = type_size(result_type);
    if (!elem || elem->kind != TYPE_KIND_INT128 || !size || size % 16 || size > 16 * 64)
        return TEMP_NONE;

    const TypeInfo *lt = ast_node_get_typeinfo(c, zero_cc_ast_get(arena, node->left));
    const TypeInfo *rt = ast_node_get_typeinfo(c, zero_cc_ast_get(arena, node->right));
    const bool lv = type_is_vector(lt), rv = type_is_vector(rt);
    if (!lv && !rv) return TEMP_NONE;
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + (int32_t)size;
    int32_t offset = -c->loc.stack_frame;
    ZcExprVal a = lower_expr_val(c, arena, node->left);
    ZcExprVal b = lower_expr_val(c, arena, node->right);
    int left = a.temp, right = b.temp;
    if (!lv && !a.is_128)
        left = zc_w32_i128_from_scalar(c, left, a.is_64, type_is_unsigned(lt));
    if (!rv && !b.is_128)
        right = zc_w32_i128_from_scalar(c, right, b.is_64, type_is_unsigned(rt));

    for (int32_t step = 0; step < (int32_t)size; step += 16) {
        int l = lv && step ? w32_addr_off(c, left, step) : left;
        int r = rv && step ? w32_addr_off(c, right, step) : right;
        int dst = zc_alloc_temp(c);
        ir_emit_lea(c, dst, BE(c)->fp_reg, offset + step);
        zc_w32_i128_divmod_into(c, op, l, r, type_is_unsigned(elem), dst);
    }
    int result = zc_alloc_temp(c);
    ir_emit_lea(c, result, BE(c)->fp_reg, offset);
    c->expr.is_float = 0;
    c->expr.is_128 = 0;
    c->expr.is_64 = 0;
    return result;
}

/* __int128 used as a truth value: 1 when any of its 128 bits is set. A
 * 64-bit temp holds both halves; ILP32 temps are object addresses. */
int zc_i128_truth(ZeroCCCompiler *c, int temp) {
    int both;
    if (zc_target_is_32bit(c)) {
        int w[4];
        w32_i128_load_words(c, temp, w);
        int lo = zc_alloc_temp(c); ir_emit_or(c, lo, w[0], w[1]);
        int hi = zc_alloc_temp(c); ir_emit_or(c, hi, w[2], w[3]);
        both = zc_alloc_temp(c); ir_emit_or(c, both, lo, hi);
    } else {
        int lo = zc_alloc_temp(c); ir_emit_lo128(c, lo, temp);
        int hi = zc_alloc_temp(c); ir_emit_hi128(c, hi, temp);
        both = zc_alloc_temp(c); ir_emit_or(c, both, lo, hi);
    }
    int truth = zc_alloc_temp(c);
    ir_emit_cmp_zero(c, both);
    ir_emit_cond_set(c, truth, CC_NE);
    c->expr.is_128 = 0;
    c->expr.is_64 = 0;
    c->expr.is_float = 0;
    return truth;
}

int zc_w32_i128_trunc64(ZeroCCCompiler *c, int addr) {
    int w[4];
    w32_i128_load_words(c, addr, w);
    int res = zc_alloc_temp(c);
    ir_emit_mk64(c, res, w[0], w[1]);
    c->expr.is_128 = 0;
    c->expr.is_64 = 1;
    c->expr.is_float = 0;
    return res;
}

/* __int128 -> float/double, correctly rounded (round-to-nearest-even).
 * Normalize the magnitude so the top bit is bit 127, jam the dropped low
 * bits into the LSB of the kept top word(s), then convert exactly and
 * scale by a power of two. The jam preserves the tie boundary: dropped
 * bits equal to exactly half with any lower sticky become greater than
 * half, and below-half stays below half. */
int zc_w32_i128_to_fp(ZeroCCCompiler *c, int addr, bool is_unsigned, bool to_f32) {
    int w[4];
    w32_i128_load_words(c, addr, w);
    int zero = w32_imm(c, 0);
    int sign = zero;
    if (!is_unsigned) {
        sign = w32_cmp_bool(c, w[3], zero, CC_LT);
        uint16_t pos = c->ir.next_label++;
        ir_emit_je(c, (uint32_t)sign, pos);
        int zero_words[4] = {zero, zero, zero, zero};
        int neg[4];
        w32_i128_add_words(c, zero_words, w, neg, true);
        for (int i = 0; i < 4; i++) ir_emit_mov_reg(c, w[i], neg[i]);
        ir_emit_label(c, pos);
    }
    int scale = w32_fconst(c, 1.0);
    /* Word-normalize: while w3 == 0, shift words up (at most 3). */
    for (int iter = 0; iter < 3; iter++) {
        int is_zero = w32_cmp_bool(c, w[3], zero, CC_EQ);
        uint16_t skip = c->ir.next_label++;
        ir_emit_je(c, (uint32_t)is_zero, skip);
        ir_emit_mov_reg(c, w[3], w[2]);
        ir_emit_mov_reg(c, w[2], w[1]);
        ir_emit_mov_reg(c, w[1], w[0]);
        ir_emit_mov_reg(c, w[0], zero);
        int inv32 = w32_fconst(c, 1.0 / 4294967296.0);
        int nscale = zc_alloc_temp(c);
        ir_emit_fmul(c, (uint32_t)nscale, (uint32_t)scale, (uint32_t)inv32);
        ir_emit_fmov(c, (uint32_t)scale, (uint32_t)nscale);
        ir_emit_label(c, skip);
    }
    /* Bit-normalize within w3. */
    static const int steps[5] = {16, 8, 4, 2, 1};
    for (int s = 0; s < 5; s++) {
        int step = steps[s];
        int top = zc_alloc_temp(c);
        ir_emit_shr(c, top, w[3], w32_imm(c, 32 - step));
        int is_zero = w32_cmp_bool(c, top, zero, CC_EQ);
        uint16_t skip = c->ir.next_label++;
        ir_emit_je(c, (uint32_t)is_zero, skip);
        int nw[4];
        for (int i = 3; i >= 0; i--) {
            nw[i] = zc_alloc_temp(c);
            ir_emit_shl(c, nw[i], w[i], w32_imm(c, step));
            if (i > 0) {
                int carry_in = zc_alloc_temp(c);
                ir_emit_shr(c, carry_in, w[i - 1], w32_imm(c, 32 - step));
                int merged = zc_alloc_temp(c);
                ir_emit_or(c, merged, nw[i], carry_in);
                nw[i] = merged;
            }
        }
        for (int i = 0; i < 4; i++) ir_emit_mov_reg(c, w[i], nw[i]);
        double factor = 1.0;
        for (int i = 0; i < step; i++) factor *= 0.5;
        int f = w32_fconst(c, factor);
        int nscale = zc_alloc_temp(c);
        ir_emit_fmul(c, (uint32_t)nscale, (uint32_t)scale, (uint32_t)f);
        ir_emit_fmov(c, (uint32_t)scale, (uint32_t)nscale);
        ir_emit_label(c, skip);
    }
    int res;
    if (to_f32) {
        /* Keep top 26 bits (24 + guard + jam bit). */
        int j = zc_alloc_temp(c);
        ir_emit_shr(c, j, w[3], w32_imm(c, 6));
        int sticky_src = zc_alloc_temp(c);
        ir_emit_and(c, sticky_src, w[3], w32_imm(c, 0x3f));
        int or1 = zc_alloc_temp(c); ir_emit_or(c, or1, sticky_src, w[2]);
        int or2 = zc_alloc_temp(c); ir_emit_or(c, or2, or1, w[1]);
        int or3 = zc_alloc_temp(c); ir_emit_or(c, or3, or2, w[0]);
        int sticky = w32_cmp_bool(c, or3, zero, CC_NE);
        int jammed = zc_alloc_temp(c); ir_emit_or(c, jammed, j, sticky);
        int d = w32_u32_to_fp(c, jammed);
        /* value = j * 2^(102) * scale */
        int big = w32_fconst(c, 5070602400912917605986812821504.0); /* 2^102 */
        int scaled = zc_alloc_temp(c);
        ir_emit_fmul(c, (uint32_t)scaled, (uint32_t)d, (uint32_t)big);
        res = zc_alloc_temp(c);
        ir_emit_fmul(c, (uint32_t)res, (uint32_t)scaled, (uint32_t)scale);
        int ss = zc_alloc_temp(c);
        ir_emit_cvtsd2ss(c, (uint32_t)ss, (uint32_t)res);
        int sd = zc_alloc_temp(c);
        ir_emit_cvtss2sd(c, (uint32_t)sd, (uint32_t)ss);
        res = sd;
    } else {
        /* Keep top 64 bits, jam w1|w0 into the LSB. */
        int sticky_src = zc_alloc_temp(c);
        ir_emit_or(c, sticky_src, w[1], w[0]);
        int sticky = w32_cmp_bool(c, sticky_src, zero, CC_NE);
        int lo = zc_alloc_temp(c);
        ir_emit_or(c, lo, w[2], sticky);
        int dhi = w32_u32_to_fp(c, w[3]);
        int dlo = w32_u32_to_fp(c, lo);
        int two32 = w32_fconst(c, 4294967296.0);
        int scaled_hi = zc_alloc_temp(c);
        ir_emit_fmul(c, (uint32_t)scaled_hi, (uint32_t)dhi, (uint32_t)two32);
        int d = zc_alloc_temp(c);
        ir_emit_fadd(c, (uint32_t)d, (uint32_t)scaled_hi, (uint32_t)dlo);
        /* value = d * 2^64 * scale */
        int big = w32_fconst(c, 18446744073709551616.0); /* 2^64 */
        int scaled = zc_alloc_temp(c);
        ir_emit_fmul(c, (uint32_t)scaled, (uint32_t)d, (uint32_t)big);
        res = zc_alloc_temp(c);
        ir_emit_fmul(c, (uint32_t)res, (uint32_t)scaled, (uint32_t)scale);
    }
    if (!is_unsigned) {
        uint16_t done = c->ir.next_label++;
        ir_emit_je(c, (uint32_t)sign, done);
        int fzero = w32_fconst(c, 0.0);
        int neg = zc_alloc_temp(c);
        ir_emit_fsub(c, (uint32_t)neg, (uint32_t)fzero, (uint32_t)res);
        ir_emit_fmov(c, (uint32_t)res, (uint32_t)neg);
        ir_emit_label(c, done);
    }
    c->expr.is_float = 1;
    c->expr.is_128 = 0;
    c->expr.is_64 = 0;
    return res;
}

/* Sprint 769: double -> __int128 / unsigned __int128 (truncating), full
 * 128-bit range on every target, via the zero_rt helper
 * zc_fp_bits_to_i128 (bit decomposition in zero_rt/core/int128.c; the
 * old path converted through signed 64-bit first, so |d| >= 2^63
 * saturated/garbaged). The double bits move through a stack slot so
 * the helper needs no FP argument convention. Result uses the target's
 * value model: address-form slot on 32-bit (helper stores the words),
 * GPR128 pair on 64-bit. Out-of-range saturates, matching the <=64-bit
 * FP->int clamp in cast.c; NaN yields 0. */
int zc_emit_fp_to_i128(ZeroCCCompiler *c, int d, bool is_unsigned) {
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t off = c->loc.stack_frame;
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -off);
    ir_emit_vstoresd(c, (uint32_t)addr, (uint32_t)d);
    int fl = zc_alloc_temp(c);
    ir_emit_mov_imm(c, fl, is_unsigned ? 1 : 0);
    int dst = zc_alloc_temp(c);
    if (zc_target_is_32bit(c)) {
        int bits_lo = zc_alloc_temp(c);
        ir_emit_load_32(c, (uint32_t)bits_lo, (uint32_t)addr);
        int addr_hi = zc_alloc_temp(c);
        int four = zc_alloc_temp(c);
        ir_emit_mov_imm(c, four, 4);
        ir_emit_add(c, addr_hi, addr, four);
        int bits_hi = zc_alloc_temp(c);
        ir_emit_load_32(c, (uint32_t)bits_hi, (uint32_t)addr_hi);
        int slot = zc_w32_i128_slot(c);
        int at[4] = {bits_lo, bits_hi, fl, slot};
        zc_emit_rt_call_4int(c, "zc_fp_bits_to_i128", at);
        c->expr.is_float = 0;
        c->expr.is_64 = 0;
        c->expr.is_128 = 1;
        return slot;
    }
    int bits = zc_alloc_temp(c);
    ir_emit_deref(c, bits, addr);
    ir_emit_mov_imm(c, dst, 0);
    int z = zc_alloc_temp(c);
    ir_emit_mov_imm(c, z, 0);
    int at[4] = {bits, fl, dst, z};
    zc_emit_rt_call_4int(c, "zc_fp_bits_to_i128", at);
    int lo = zc_alloc_temp(c);
    ir_emit_mov_reg(c, lo, VREG_0);
    int hi = zc_alloc_temp(c);
    ir_emit_mov_reg(c, hi, VREG_2);
    int res = zc_alloc_temp(c);
    ir_emit_mk128(c, res, lo, hi);
    c->expr.is_float = 0;
    c->expr.is_64 = 0;
    c->expr.is_128 = 1;
    return res;
}

/* -------------------------------------------------------------------------
 * 64-bit atomics on 32-bit targets (Sprint 1402): the value goes through
 * 8-byte frame slots into zero_rt's __zc_atomic64_{rmw,cas}.
 * ------------------------------------------------------------------------- */
static int w32_a64_slot(ZeroCCCompiler *c) {
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int slot = zc_alloc_temp(c);
    ir_emit_lea(c, slot, BE(c)->fp_reg, -c->loc.stack_frame);
    return slot;
}

int zc_w32_a64_const(ZeroCCCompiler *c, int64_t value, bool as_double) {
    int slot = w32_a64_slot(c);
    if (as_double) {
        int d = w32_fconst(c, (double)value);
        ir_emit_vstoresd(c, (uint32_t)slot, (uint32_t)d);
    } else {
        int v = zc_alloc_temp(c);
        ir_emit_mov64_imm(c, v, value);
        ir_emit_store64(c, v, slot, 0);
    }
    return slot;
}

/* Lower `ref`, convert it to long long (or double) and leave it in a slot. */
int zc_w32_a64_operand(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref, bool as_double) {
    ZcExprVal v = lower_expr_val(c, arena, ref);
    TypeInfo *ti = ast_node_get_typeinfo(c, zero_cc_ast_get(arena, ref));
    int val = v.temp;
    if (as_double) {
        if (!v.is_float)
            val = zc_emit_int_to_double_node(c, arena, ref, val, false);
        int slot = w32_a64_slot(c);
        ir_emit_vstoresd(c, (uint32_t)slot, (uint32_t)val);
        return slot;
    }
    if (v.is_float) {
        val = zc_wide32_fp_to_i64(c, val);
    } else if (!v.is_64) {
        int w = zc_alloc_temp(c);
        if (ti && type_is_unsigned(ti)) ir_emit_zext32_64(c, w, val);
        else ir_emit_sext32_64(c, w, val);
        val = w;
    }
    int slot = w32_a64_slot(c);
    ir_emit_store64(c, val, slot, 0);
    return slot;
}

/* Read a slot back as the expression result. */
int zc_w32_a64_result(ZeroCCCompiler *c, int slot, bool as_double) {
    int r = zc_alloc_temp(c);
    if (as_double) {
        ir_emit_vloadsd(c, (uint32_t)r, (uint32_t)slot);
        zc_temp_tag_set(c, (uint32_t)r, ZC_TAG_FLOAT(ZC_TAGW_8));
    } else {
        ir_emit_load64(c, r, slot, 0);
    }
    c->expr.is_float = as_double ? 1 : 0;
    c->expr.is_64 = as_double ? 0 : 1;
    c->expr.is_128 = 0;
    c->expr.cx_valid = 0;
    return r;
}

/* Returns the slot holding the old value (new with ZC_A64_NEW). */
int zc_w32_a64_rmw(ZeroCCCompiler *c, int obj, int value_addr, int op) {
    int out = w32_a64_slot(c);
    int code = zc_alloc_temp(c);
    ir_emit_mov_imm(c, code, op);
    int at[4] = {obj, value_addr, out, code};
    zc_emit_rt_call_4int(c, "__zc_atomic64_rmw", at);
    return out;
}

/* Returns the success temp; *expected_addr receives the value seen. */
int zc_w32_a64_cas(ZeroCCCompiler *c, int obj, int expected_addr, int desired_addr) {
    int z = zc_alloc_temp(c);
    ir_emit_mov_imm(c, z, 0);
    int at[4] = {obj, expected_addr, desired_addr, z};
    zc_emit_rt_call_4int(c, "__zc_atomic64_cas", at);
    int ok = zc_alloc_temp(c);
    ir_emit_mov_reg(c, ok, VREG_0);
    return ok;
}

/* Compound assignment and ++/-- on a 64-bit _Atomic object: the helper does
 * the arithmetic. node->right == AST_NULL means "by one". */
bool zc_w32_a64_compound(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node,
                         const TypeInfo *lhs_ti, int *res, int *old_out) {
    bool fp = type_is_floating(lhs_ti);
    ZeroCCASTNode *rhs = node->right != AST_NULL ? zero_cc_ast_get(arena, node->right) : NULL;
    TypeInfo *rti = rhs ? ast_node_get_typeinfo(c, rhs) : NULL;
    if (!fp && rti && type_is_floating(rti)) return false;
    bool uns = type_is_unsigned(lhs_ti) || (rti && type_is_unsigned(rti) && type_size(rti) == 8);
    int op;
    switch (node->aux.op) {
    case TK_ADD_ASSIGN: op = ZC_A64_ADD; break;
    case TK_SUB_ASSIGN: op = ZC_A64_SUB; break;
    case TK_AND_ASSIGN: op = ZC_A64_AND; break;
    case TK_OR_ASSIGN:  op = ZC_A64_OR; break;
    case TK_XOR_ASSIGN: op = ZC_A64_XOR; break;
    case TK_MUL_ASSIGN: op = ZC_A64_MUL; break;
    case TK_DIV_ASSIGN: op = uns ? ZC_A64_UDIV : ZC_A64_SDIV; break;
    case TK_MOD_ASSIGN: op = uns ? ZC_A64_UMOD : ZC_A64_SMOD; break;
    case TK_SHL_ASSIGN: op = ZC_A64_SHL; break;
    case TK_SHR_ASSIGN: op = type_is_unsigned(lhs_ti) ? ZC_A64_SHR : ZC_A64_SAR; break;
    default: return false;
    }
    int addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
    if (addr == TEMP_NONE) return false;
    int value = rhs ? zc_w32_a64_operand(c, arena, node->right, fp)
                    : zc_w32_a64_const(c, 1, fp);
    if (fp) op |= ZC_A64_DOUBLE;
    int old = zc_w32_a64_rmw(c, addr, value, old_out ? op : (op | ZC_A64_NEW));
    if (old_out) {
        /* Postfix: keep the old value; the updated one is unused. */
        *old_out = zc_w32_a64_result(c, old, fp);
        *res = *old_out;
    } else {
        *res = zc_w32_a64_result(c, old, fp);
    }
    return true;
}

/* A 64-bit integer or double _Atomic object on a 32-bit target, where a
 * plain access would be two word accesses. */
bool zc_w32_a64_object(ZeroCCCompiler *c, const TypeInfo *ti) {
    return zc_target_is_32bit(c) && ti && (ti->modifiers & TYPE_MOD_ATOMIC) &&
           (type_is_integer(ti) || ti->kind == TYPE_KIND_ENUM || type_is_floating(ti)) &&
           ti->kind != TYPE_KIND_COMPLEX && !ti->is_decimal && !ti->is_long_double &&
           !ti->is_float128 && type_size(ti) == 8;
}

/* Rvalue read of such an lvalue (Sprint 1406). */
bool zc_w32_a64_load(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref,
                     ZeroCCASTNode *node, int *res) {
    bool lvalue = node->tag == NODE_IDENT || node->tag == NODE_MEMBER ||
                  node->tag == NODE_INDEX ||
                  (node->tag == NODE_UNOP && node->aux.op == TK_STAR);
    if (!lvalue || (node->flags & NODE_MEMBER_IS_BITFIELD)) return false;
    TypeInfo *ti = ast_node_get_typeinfo(c, node);
    if (!zc_w32_a64_object(c, ti)) return false;
    bool fp = type_is_floating(ti);
    int addr = zero_cc_lower_lvalue_addr(c, arena, ref);
    if (addr == TEMP_NONE) return false;
    int zero = zc_w32_a64_const(c, 0, false);
    *res = zc_w32_a64_result(c, zc_w32_a64_rmw(c, addr, zero, ZC_A64_LOAD), fp);
    return true;
}
