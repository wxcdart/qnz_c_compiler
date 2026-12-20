#ifndef ZERO_CC_FP_CONST_VALUE_H
#define ZERO_CC_FP_CONST_VALUE_H

#include "zero_cc/parser/init_common.h"
#include "zero_cc/parser/quad_fold.h"
#include "zero_cc/parser/x87_ext80_fold.h"

enum { ZC_QV_INT, ZC_QV_UINT, ZC_QV_FLOAT, ZC_QV_DOUBLE, ZC_QV_EXT80, ZC_QV_QUAD };

typedef struct {
    int kind;
    uint64_t lo, hi; /* ZC_QV_QUAD or ZC_QV_EXT80 (significand, sign/exponent) */
    double d;        /* ZC_QV_DOUBLE */
    float f;         /* ZC_QV_FLOAT */
    int64_t i;       /* ZC_QV_INT */
    uint64_t u;      /* ZC_QV_UINT */
} zc_qval;

static inline void zc_qv_to_quad(const zc_qval *v, uint64_t *lo, uint64_t *hi) {
    switch (v->kind) {
    case ZC_QV_QUAD: *lo = v->lo; *hi = v->hi; break;
    case ZC_QV_EXT80: zc_ext80_to_binary128((ZcExt80){v->lo, (uint16_t)v->hi}, lo, hi); break;
    case ZC_QV_DOUBLE: zc_quad_from_double(v->d, lo, hi); break;
    case ZC_QV_FLOAT: zc_quad_from_double((double)v->f, lo, hi); break;
    case ZC_QV_INT: zc_qf_from_i64_bits(v->i, lo, hi); break;
    default: zc_qf_from_u64_bits(v->u, lo, hi); break;
    }
}
static inline ZcExt80 zc_qv_to_ext80(const zc_qval *v) {
    if (v->kind == ZC_QV_EXT80) return (ZcExt80){v->lo, (uint16_t)v->hi};
    uint64_t lo, hi;
    zc_qv_to_quad(v, &lo, &hi);
    return zc_ext80_from_binary128(lo, hi);
}
static inline double zc_qv_to_double(const zc_qval *v) {
    switch (v->kind) {
    case ZC_QV_QUAD: return zc_qf_bits_to_double(v->lo, v->hi);
    case ZC_QV_EXT80: {
        uint64_t lo, hi;
        zc_qv_to_quad(v, &lo, &hi);
        return zc_qf_bits_to_double(lo, hi);
    }
    case ZC_QV_FLOAT: return (double)v->f;
    case ZC_QV_INT: return (double)v->i;
    case ZC_QV_UINT: return (double)v->u;
    default: return v->d;
    }
}
/* Binary64 round-to-odd preserves which side of any binary16 or
 * bfloat16 midpoint the original extended number was on. Their rounding
 * boundaries are comfortably inside the normal binary64 exponent range. */
static inline double zc_qv_to_narrow16_input(const zc_qval *v) {
    if (v->kind != ZC_QV_EXT80 || (v->hi & ZC_EXT80_INF) == ZC_EXT80_INF)
        return zc_qv_to_double(v);
    zc_qval odd = *v;
    const uint64_t dropped = (UINT64_C(1) << 11) - 1;
    odd.lo = (v->lo & ~dropped) | ((uint64_t)((v->lo & dropped) != 0) << 11);
    return zc_qv_to_double(&odd);
}

static inline float zc_qv_to_float(const zc_qval *v) {
    switch (v->kind) {
    case ZC_QV_QUAD: return zc_qf_bits_to_float(v->lo, v->hi);
    case ZC_QV_EXT80: {
        uint64_t lo, hi;
        zc_qv_to_quad(v, &lo, &hi);
        return zc_qf_bits_to_float(lo, hi);
    }
    case ZC_QV_DOUBLE: return (float)v->d;
    case ZC_QV_INT: return (float)v->i;
    case ZC_QV_UINT: return (float)v->u;
    default: return v->f;
    }
}
static inline int64_t zc_qv_to_i64(const zc_qval *v) {
    switch (v->kind) {
    case ZC_QV_QUAD: return zc_qf_bits_to_i64(v->lo, v->hi);
    case ZC_QV_EXT80: {
        uint64_t lo, hi;
        zc_qv_to_quad(v, &lo, &hi);
        return zc_qf_bits_to_i64(lo, hi);
    }
    case ZC_QV_DOUBLE: return (int64_t)v->d;
    case ZC_QV_FLOAT: return (int64_t)v->f;
    case ZC_QV_UINT: return (int64_t)v->u;
    default: return v->i;
    }
}
static inline uint64_t zc_qv_to_u64(const zc_qval *v) {
    switch (v->kind) {
    case ZC_QV_QUAD: return zc_qf_bits_to_u64(v->lo, v->hi);
    case ZC_QV_EXT80: {
        uint64_t lo, hi;
        zc_qv_to_quad(v, &lo, &hi);
        return zc_qf_bits_to_u64(lo, hi);
    }
    case ZC_QV_DOUBLE: return (uint64_t)v->d;
    case ZC_QV_FLOAT: return (uint64_t)v->f;
    case ZC_QV_INT: return (uint64_t)v->i;
    default: return v->u;
    }
}
static inline int zc_qv_nonzero(const zc_qval *v) {
    switch (v->kind) {
    case ZC_QV_EXT80: return v->lo != 0;
    case ZC_QV_QUAD: return (v->lo | (v->hi & 0x7FFFFFFFFFFFFFFFULL)) != 0;
    case ZC_QV_DOUBLE: return v->d != 0.0;
    case ZC_QV_FLOAT: return v->f != 0.0f;
    case ZC_QV_INT: return v->i != 0;
    default: return v->u != 0;
    }
}

static inline double zc_qv_half_bits_to_double(uint16_t h) {
    uint64_t sign = (uint64_t)((h >> 15) & 1) << 63;
    uint32_t exp = (h >> 10) & 0x1F, frac = h & 0x3FF;
    uint64_t db;
    if (exp == 0x1F) {
        db = sign | (0x7FFULL << 52) | ((uint64_t)frac << 42);
    } else if (exp == 0) {
        if (!frac) {
            db = sign;
        } else { /* normalize the subnormal half into a normal double */
            int e = -14;
            uint32_t m = frac;
            while (!(m & 0x400)) { m <<= 1; e--; }
            db = sign | ((uint64_t)(e + 1023) << 52) | ((uint64_t)(m & 0x3FF) << 42);
        }
    } else {
        db = sign | ((uint64_t)(exp - 15 + 1023) << 52) | ((uint64_t)frac << 42);
    }
    double dv;
    memcpy(&dv, &db, sizeof(dv));
    return dv;
}

/* Convert *v to the cast target type t (C conversion semantics,
 * including integer width truncation). Returns 0 for target types
 * a scalar constant folder cannot produce (pointers, __int128,
 * aggregates). */
static inline int zc_qv_cast(ZeroCCCompiler *c, const ZeroCCType *t, zc_qval *v) {
    if (c && c->opts.ext80_long_double && t->is_long_double && t->tag == TYPE_DOUBLE && !t->is_float128) {
        ZcExt80 x = zc_qv_to_ext80(v);
        v->kind = ZC_QV_EXT80; v->lo = x.sig; v->hi = x.se;
        return 1;
    }
    if (t->is_float128 || t->is_long_double) {
        uint64_t lo, hi;
        zc_qv_to_quad(v, &lo, &hi);
        v->kind = ZC_QV_QUAD; v->lo = lo; v->hi = hi;
        return 1;
    }
    if (t->is_half) { /* round through binary16, keep as exact double */
        v->d = zc_qv_half_bits_to_double(zero_cc_double_to_half_bits(zc_qv_to_narrow16_input(v)));
        v->kind = ZC_QV_DOUBLE;
        return 1;
    }
    if (t->is_bf16) { /* round through bfloat16, keep as exact double */
        v->d = zero_cc_bf16_bits_to_double(zero_cc_double_to_bf16_bits(zc_qv_to_narrow16_input(v)));
        v->kind = ZC_QV_DOUBLE;
        return 1;
    }
    switch (t->tag) {
    case TYPE_FLOAT:
        v->f = zc_qv_to_float(v); v->kind = ZC_QV_FLOAT; return 1;
    case TYPE_DOUBLE:
        v->d = zc_qv_to_double(v); v->kind = ZC_QV_DOUBLE; return 1;
    case TYPE_BOOL:
        v->u = zc_qv_nonzero(v) ? 1 : 0; v->kind = ZC_QV_UINT; return 1;
    case TYPE_INT8: case TYPE_INT16: case TYPE_INT32: case TYPE_INT64: case TYPE_ENUM: {
        int64_t x = zc_qv_to_i64(v);
        int bits = (int)(t->size * 8);
        if (bits < 64) {
            uint64_t m = (uint64_t)x & ((1ULL << bits) - 1);
            if (m & (1ULL << (bits - 1))) m |= ~0ULL << bits;
            x = (int64_t)m;
        }
        v->i = x; v->kind = ZC_QV_INT; return 1;
    }
    case TYPE_UINT8: case TYPE_UINT16: case TYPE_UINT32: case TYPE_UINT64: {
        uint64_t x = zc_qv_to_u64(v);
        int bits = (int)(t->size * 8);
        if (bits < 64) x &= (1ULL << bits) - 1;
        v->u = x; v->kind = ZC_QV_UINT; return 1;
    }
    default:
        return 0;
    }
}

static inline int zc_qv_rank(int kind) {
    static const int rank[] = {1, 1, 2, 3, 4, 5};
    return rank[kind];
}

static inline int zc_qv_common_kind(const zc_qval *a, const zc_qval *b) {
    if (zc_qv_rank(a->kind) > zc_qv_rank(b->kind)) return a->kind;
    if (zc_qv_rank(a->kind) < zc_qv_rank(b->kind)) return b->kind;
    return a->kind == ZC_QV_UINT || b->kind == ZC_QV_UINT ? ZC_QV_UINT : a->kind;
}

static inline zc_qval zc_qv_convert_kind(const zc_qval *v, int kind) {
    if (v->kind == kind) return *v;
    zc_qval out = {.kind = kind};
    switch (kind) {
    case ZC_QV_QUAD: zc_qv_to_quad(v, &out.lo, &out.hi); break;
    case ZC_QV_EXT80: {
        ZcExt80 x = zc_qv_to_ext80(v);
        out.lo = x.sig; out.hi = x.se;
        break;
    }
    case ZC_QV_DOUBLE: out.d = zc_qv_to_double(v); break;
    case ZC_QV_FLOAT: out.f = zc_qv_to_float(v); break;
    case ZC_QV_UINT: out.u = zc_qv_to_u64(v); break;
    default: out.i = zc_qv_to_i64(v); break;
    }
    return out;
}

/* Return -1/0/+1 or 2 for unordered. Encoding as binary128 is exact
 * after the C common type is selected, and avoids host FP exceptions. */
static inline int zc_qv_compare(const zc_qval *a, const zc_qval *b) {
    int kind = zc_qv_common_kind(a, b);
    zc_qval x = zc_qv_convert_kind(a, kind), y = zc_qv_convert_kind(b, kind);
    uint64_t lo, hi, blo, bhi;
    zc_qv_to_quad(&x, &lo, &hi);
    zc_qv_to_quad(&y, &blo, &bhi);
    uint64_t xm = hi & INT64_MAX, ym = bhi & INT64_MAX;
    uint64_t inf = UINT64_C(0x7fff000000000000);
    if (xm > inf || ym > inf || (xm == inf && lo) || (ym == inf && blo)) return 2;
    if ((xm | ym | lo | blo) == 0) return 0;
    bool neg = (hi >> 63) != 0, bneg = (bhi >> 63) != 0;
    if (neg != bneg) return neg ? -1 : 1;
    int cmp = xm != ym ? (xm < ym ? -1 : 1) : lo != blo ? (lo < blo ? -1 : 1) : 0;
    return neg ? -cmp : cmp;
}

static inline int zc_qv_binop(ZeroCCTokType op, const zc_qval *a, const zc_qval *b, zc_qval *r) {
    static const int rank[6] = {1, 1, 2, 3, 4, 5}; /* by ZC_QV_* kind */
    int ck = (rank[a->kind] >= rank[b->kind]) ? a->kind : b->kind;
    if (ck == ZC_QV_INT && (a->kind == ZC_QV_UINT || b->kind == ZC_QV_UINT)) ck = ZC_QV_UINT;
    switch (ck) {
    case ZC_QV_EXT80: {
        ZcExt80 x = zc_qv_to_ext80(a), y = zc_qv_to_ext80(b), z;
        switch (op) {
        case TK_PLUS: case TK_MINUS: z = zc_ext80_addsub(x, y, op == TK_MINUS); break;
        case TK_STAR: z = zc_ext80_mul(x, y); break;
        case TK_SLASH: z = zc_ext80_div(x, y); break;
        default: return 0;
        }
        r->kind = ZC_QV_EXT80; r->lo = z.sig; r->hi = z.se;
        return 1;
    }
    case ZC_QV_QUAD: {
        uint64_t alo, ahi, blo, bhi;
        zc_qv_to_quad(a, &alo, &ahi);
        zc_qv_to_quad(b, &blo, &bhi);
        r->kind = ZC_QV_QUAD;
        switch (op) {
        case TK_PLUS: zc_qf_add(alo, ahi, blo, bhi, &r->lo, &r->hi); return 1;
        case TK_MINUS: zc_qf_sub(alo, ahi, blo, bhi, &r->lo, &r->hi); return 1;
        case TK_STAR: zc_qf_mul(alo, ahi, blo, bhi, &r->lo, &r->hi); return 1;
        case TK_SLASH: zc_qf_div(alo, ahi, blo, bhi, &r->lo, &r->hi); return 1;
        default: return 0;
        }
    }
    case ZC_QV_DOUBLE: {
        double x = zc_qv_to_double(a), y = zc_qv_to_double(b);
        r->kind = ZC_QV_DOUBLE;
        switch (op) {
        case TK_PLUS: r->d = x + y; return 1;
        case TK_MINUS: r->d = x - y; return 1;
        case TK_STAR: r->d = x * y; return 1;
        case TK_SLASH: r->d = x / y; return 1;
        default: return 0;
        }
    }
    case ZC_QV_FLOAT: {
        float x = zc_qv_to_float(a), y = zc_qv_to_float(b);
        r->kind = ZC_QV_FLOAT;
        switch (op) {
        case TK_PLUS: r->f = x + y; return 1;
        case TK_MINUS: r->f = x - y; return 1;
        case TK_STAR: r->f = x * y; return 1;
        case TK_SLASH: r->f = x / y; return 1;
        default: return 0;
        }
    }
    case ZC_QV_UINT: {
        uint64_t x = zc_qv_to_u64(a), y = zc_qv_to_u64(b);
        r->kind = ZC_QV_UINT;
        switch (op) {
        case TK_PLUS: r->u = x + y; return 1;
        case TK_MINUS: r->u = x - y; return 1;
        case TK_STAR: r->u = x * y; return 1;
        case TK_SLASH: if (!y) return 0; r->u = x / y; return 1;
        case TK_PERCENT: if (!y) return 0; r->u = x % y; return 1;
        default: return 0;
        }
    }
    default: { /* ZC_QV_INT */
        int64_t x = zc_qv_to_i64(a), y = zc_qv_to_i64(b);
        r->kind = ZC_QV_INT;
        switch (op) {
        case TK_PLUS: r->i = (int64_t)((uint64_t)x + (uint64_t)y); return 1;
        case TK_MINUS: r->i = (int64_t)((uint64_t)x - (uint64_t)y); return 1;
        case TK_STAR: r->i = (int64_t)((uint64_t)x * (uint64_t)y); return 1;
        case TK_SLASH:
            if (!y) return 0;
            r->i = (y == -1) ? (int64_t)(0ULL - (uint64_t)x) : x / y; return 1;
        case TK_PERCENT:
            if (!y) return 0;
            r->i = (y == -1) ? 0 : x % y; return 1;
        default: return 0;
        }
    }
    }
}

/* __builtin_{inf,nan,nans}<suffix> as a constant, mirroring the
 * lowering's suffix table and patterns (payload strings ignored).
 * Returns 1 when nm names one of the special constants. */
#endif
