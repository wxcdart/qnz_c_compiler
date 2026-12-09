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
