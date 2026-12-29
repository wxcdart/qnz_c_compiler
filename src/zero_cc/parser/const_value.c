/* Compile-time evaluator value representation and arithmetic. */
#include <string.h>
#include "zero_cc/parser/const_eval.h"

/* An integer's value as a double; unsigned values keep their magnitude. */
static double zc_cv_num(ZCConstVal v) {
    return v.signed_ ? (double)v.i : (double)(uint64_t)v.i;
}

ZCConstVal zc_cv_int(int64_t i) {
    ZCConstVal v;
    v.kind = ZC_CV_INT;
    v.i = i;
    v.r = (double)i;
    v.im = 0.0;
    v.hi = 0;
    v.w128 = false;
    /* Sprint 1043 (OpenSSL stack.c max_nodes): signed_ tracks the
     * 64-bit operand signedness too, not only w128.  Default signed;
     * unsigned literals/casts clear it, and div/mod/cmp honor the
     * usual arithmetic conversions (either unsigned -> unsigned).
     * Without this, SIZE_MAX/sizeof(void*) folded as (-1)/8 == 0 and
     * max_nodes became 0, so every OPENSSL_sk_push failed. */
    v.signed_ = true;
    v.ptr = NULL;
    v.ptr_elem_size = 0;
    v.ptr_elem_tag = 0;
    v.int_tag = TYPE_VOID;
    return v;
}

ZCConstVal zc_cv_float(double r) {
    ZCConstVal v;
    v.kind = ZC_CV_FLOAT;
    v.i = (int64_t)r;
    v.r = r;
    v.im = 0.0;
    v.hi = 0;
    v.w128 = false;
    v.signed_ = false;
    v.ptr = NULL;
    v.ptr_elem_size = 0;
    v.ptr_elem_tag = 0;
    v.int_tag = TYPE_VOID;
    return v;
}

ZCConstVal zc_cv_complex(double r, double im) {
    ZCConstVal v;
    v.kind = ZC_CV_COMPLEX;
    v.i = (int64_t)r;
    v.r = r;
    v.im = im;
    v.hi = 0;
    v.w128 = false;
    v.signed_ = false;
    v.ptr = NULL;
    v.ptr_elem_size = 0;
    v.ptr_elem_tag = 0;
    v.int_tag = TYPE_VOID;
    return v;
}

ZCConstVal zc_cv_ptr(uint8_t *ptr, uint32_t elem_size, uint8_t elem_tag) {
    ZCConstVal v;
    v.kind = ZC_CV_PTR;
    v.i = (int64_t)(uintptr_t)ptr;
    v.r = 0.0;
    v.im = 0.0;
    v.hi = 0;
    v.w128 = false;
    v.signed_ = false;
    v.ptr = ptr;
    v.ptr_elem_size = elem_size ? elem_size : 1;
    v.ptr_elem_tag = elem_tag;
    v.int_tag = TYPE_VOID;
    return v;
}

ZCConstVal zc_cv_deref(ZCConstVal p, int64_t index) {
    if (p.kind != ZC_CV_PTR || !p.ptr) return zc_cv_int(0);
    uint32_t esz = p.ptr_elem_size ? p.ptr_elem_size : 1;
    const uint8_t *addr = p.ptr + index * (int64_t)esz;
    switch ((ZeroTypeTag)p.ptr_elem_tag) {
        case TYPE_FLOAT: {
            float f = 0.0f;
            memcpy(&f, addr, 4);
            return zc_cv_float((double)f);
        }
        case TYPE_DOUBLE: {
            double d = 0.0;
            memcpy(&d, addr, 8);
            return zc_cv_float(d);
        }
        case TYPE_BOOL:
            return zc_cv_int(addr[0] ? 1 : 0);
        case TYPE_INT8:
            return zc_cv_int((int64_t)(int8_t)addr[0]);
        case TYPE_UINT8:
            return zc_cv_int((int64_t)(uint8_t)addr[0]);
        case TYPE_INT16: {
            int16_t v = 0;
            memcpy(&v, addr, 2);
            return zc_cv_int((int64_t)v);
        }
        case TYPE_UINT16: {
            uint16_t v = 0;
            memcpy(&v, addr, 2);
            return zc_cv_int((int64_t)v);
        }
        case TYPE_INT32: {
            int32_t v = 0;
            memcpy(&v, addr, 4);
            return zc_cv_int((int64_t)v);
        }
        case TYPE_UINT32: {
            uint32_t v = 0;
            memcpy(&v, addr, 4);
            return zc_cv_int((int64_t)v);
        }
        case TYPE_INT64:
        case TYPE_UINT64: {
            int64_t v = 0;
            memcpy(&v, addr, 8);
            return zc_cv_int(v);
        }
        case TYPE_PTR: {
            uintptr_t raw = 0;
            memcpy(&raw, addr, sizeof(uintptr_t));
            return zc_cv_ptr((uint8_t *)raw, 1, TYPE_INT8);
        }
        default: {
            uint64_t bits = 0;
            size_t sz = (esz > 0 && esz <= 8) ? esz : 4;
            for (size_t b = 0; b < sz; b++) bits |= (uint64_t)addr[b] << (8 * b);
            int64_t sv = (int64_t)bits;
            if (sz < 8) sv = (sv << (64 - sz * 8)) >> (64 - sz * 8);
            return zc_cv_int(sv);
        }
    }
}

void zc_cv_store(ZCConstVal p, int64_t index, ZCConstVal val) {
    if (p.kind != ZC_CV_PTR || !p.ptr) return;
    uint32_t esz = p.ptr_elem_size ? p.ptr_elem_size : 1;
    uint8_t *addr = p.ptr + index * (int64_t)esz;
    switch ((ZeroTypeTag)p.ptr_elem_tag) {
        case TYPE_FLOAT: {
            float f = (val.kind == ZC_CV_INT) ? (float)val.i : (float)val.r;
            memcpy(addr, &f, 4);
            break;
        }
        case TYPE_DOUBLE: {
            double d = (val.kind == ZC_CV_INT) ? (double)val.i : val.r;
            memcpy(addr, &d, 8);
            break;
        }
        case TYPE_BOOL:
            addr[0] = zc_cv_is_true(val) ? 1 : 0;
            break;
        case TYPE_INT8:
        case TYPE_UINT8: {
            int64_t iv = (val.kind == ZC_CV_FLOAT) ? (int64_t)val.r : val.i;
            addr[0] = (uint8_t)iv;
            break;
        }
        case TYPE_INT16:
        case TYPE_UINT16: {
            int64_t iv = (val.kind == ZC_CV_FLOAT) ? (int64_t)val.r : val.i;
            uint16_t u = (uint16_t)iv;
            memcpy(addr, &u, 2);
            break;
        }
        case TYPE_INT32:
        case TYPE_UINT32: {
            int64_t iv = (val.kind == ZC_CV_FLOAT) ? (int64_t)val.r : val.i;
            uint32_t u = (uint32_t)iv;
            memcpy(addr, &u, 4);
            break;
        }
        case TYPE_INT64:
        case TYPE_UINT64:
        case TYPE_PTR:
        default: {
            int64_t iv = (val.kind == ZC_CV_FLOAT) ? (int64_t)val.r : val.i;
            size_t sz = (esz > 0 && esz <= 8) ? esz : 8;
            memcpy(addr, &iv, sz);
            break;
        }
    }
}

/* Promote a 64-bit int value to 128 bits (sign- or zero-extend). A no-op
 * for values that are already 128-bit. */
ZCConstVal zc_cv_promote128(ZCConstVal v) {
    if (v.kind == ZC_CV_INT && !v.w128) {
        v.hi = (v.signed_ && v.i < 0) ? ~0ULL : 0;
        v.w128 = true;
    }
    return v;
}

/* True (negative) when a signed 128-bit value's top bit is set. */
bool zc_cv128_negative(ZCConstVal v) {
    return v.w128 && v.signed_ && (v.hi >> 63) != 0;
}

/* 128-bit two's-complement negation (in place, w128 preserved). */
ZCConstVal zc_cv128_neg(ZCConstVal v) {
    if (v.kind == ZC_CV_INT && v.w128) {
        uint64_t lo = (uint64_t)v.i;
        uint64_t nlo = ~lo + 1;
        v.i = (int64_t)nlo;
        v.hi = ~v.hi + (nlo == 0);
    } else if (v.kind == ZC_CV_INT) {
        v.i = -v.i;  /* signedness preserved: -(unsigned) stays unsigned */
    }
    return v;
}

bool zc_cv_is_true(ZCConstVal v) {
    if (v.kind == ZC_CV_COMPLEX) return v.r != 0.0 || v.im != 0.0;
    if (v.kind == ZC_CV_FLOAT) return v.r != 0.0;
    if (v.w128) return v.i != 0 || v.hi != 0;
    return v.i != 0;
}

ZCConstVal zc_cv_cast(ZCConstVal v, ZeroCCType ty) {
    if (ty.tag == TYPE_PTR || ty.tag == TYPE_ARRAY) {
        uint32_t esz = (ty.base && ty.base->size > 0) ? (uint32_t)ty.base->size : 1;
        uint8_t etag = (ty.base && ty.base->tag != TYPE_VOID) ? (uint8_t)ty.base->tag : TYPE_INT8;
        if (v.kind == ZC_CV_PTR) {
            if (ty.base && ty.base->tag != TYPE_VOID) {
                v.ptr_elem_size = esz;
                v.ptr_elem_tag = etag;
            }
            return v;
        }
        int64_t addr = (v.kind == ZC_CV_INT) ? v.i : (int64_t)v.r;
        return zc_cv_ptr((uint8_t *)(uintptr_t)addr, esz, etag);
    }
    if (ty.is_complex) {
        double r = (v.kind == ZC_CV_INT || v.kind == ZC_CV_PTR) ? zc_cv_num(v) : v.r;
        double im = (v.kind == ZC_CV_COMPLEX) ? v.im : 0.0;
        return zc_cv_complex(r, im);
    }
    if (ty.tag == TYPE_FLOAT || ty.tag == TYPE_DOUBLE) {
        double r = (v.kind == ZC_CV_INT || v.kind == ZC_CV_PTR) ? zc_cv_num(v) : v.r;
        return zc_cv_float(r);
    }
    /* GNU __int128 cast target: widen the 64-bit value into (hi, lo),
     * zero-extended for __uint128_t, sign-extended for __int128. Casting a
     * 128-bit value to a 64-bit type truncates to the low half. */
    if (ty.tag == TYPE_INT128 || ty.tag == TYPE_UINT128) {
        ZCConstVal w = (v.kind == ZC_CV_INT) ? v : zc_cv_int((int64_t)v.r);
        w.signed_ = (ty.tag == TYPE_INT128);
        if (!w.w128) {
            w.hi = (w.signed_ && w.i < 0) ? ~0ULL : 0;
            w.w128 = true;
        }
        return w;
    }
    if (v.w128 && v.kind == ZC_CV_INT) {
        v.hi = 0;  /* truncate to the low 64 bits */
        v.w128 = false;
    }
    /* _Bool conversion is value != 0 (C99 6.3.1.2), not truncation:
     * (_Bool)0.5 and (_Bool)NAN are 1. */
    if (ty.tag == TYPE_BOOL) return zc_cv_int(zc_cv_is_true(v) ? 1 : 0);
    int64_t val = (v.kind == ZC_CV_INT || v.kind == ZC_CV_PTR) ? v.i : (int64_t)v.r;
    uint64_t u = (uint64_t)val;
    switch (ty.tag) {
        case TYPE_INT8:   u &= 0xFFULL;       u = (uint64_t)(((int64_t)(u << 56)) >> 56); break;
        case TYPE_UINT8:  u &= 0xFFULL; break;
        case TYPE_INT16:  u &= 0xFFFFULL;     u = (uint64_t)(((int64_t)(u << 48)) >> 48); break;
        case TYPE_UINT16: u &= 0xFFFFULL; break;
        case TYPE_INT32:  u &= 0xFFFFFFFFULL; u = (uint64_t)(((int64_t)(u << 32)) >> 32); break;
        case TYPE_UINT32: u &= 0xFFFFFFFFULL; break;
        case TYPE_INT64:
        case TYPE_UINT64:
        default:
            break;
    }
    ZCConstVal r = zc_cv_int((int64_t)u);
    r.signed_ = !(ty.tag == TYPE_UINT8 || ty.tag == TYPE_UINT16 ||
                  ty.tag == TYPE_UINT32 || ty.tag == TYPE_UINT64 ||
                  ty.tag == TYPE_BOOL);
    return r;
}

ZCConstVal zc_cv_add(ZCConstVal a, ZCConstVal b) {
    if (a.kind == ZC_CV_PTR && b.kind == ZC_CV_INT) {
        uint32_t esz = a.ptr_elem_size ? a.ptr_elem_size : 1;
        uint8_t *np = a.ptr ? (a.ptr + b.i * (int64_t)esz) : (uint8_t *)(uintptr_t)(b.i * (int64_t)esz);
        return zc_cv_ptr(np, esz, a.ptr_elem_tag);
    }
    if (a.kind == ZC_CV_INT && b.kind == ZC_CV_PTR) {
        uint32_t esz = b.ptr_elem_size ? b.ptr_elem_size : 1;
        uint8_t *np = b.ptr ? (b.ptr + a.i * (int64_t)esz) : (uint8_t *)(uintptr_t)(a.i * (int64_t)esz);
        return zc_cv_ptr(np, esz, b.ptr_elem_tag);
    }
    if (a.kind == ZC_CV_COMPLEX || b.kind == ZC_CV_COMPLEX) {
        double ar = (a.kind == ZC_CV_INT) ? zc_cv_num(a) : a.r;
        double ai = (a.kind == ZC_CV_COMPLEX) ? a.im : 0.0;
        double br = (b.kind == ZC_CV_INT) ? zc_cv_num(b) : b.r;
        double bi = (b.kind == ZC_CV_COMPLEX) ? b.im : 0.0;
        return zc_cv_complex(ar + br, ai + bi);
    }
    if (a.kind == ZC_CV_FLOAT || b.kind == ZC_CV_FLOAT) {
        double ar = (a.kind == ZC_CV_INT) ? zc_cv_num(a) : a.r;
        double br = (b.kind == ZC_CV_INT) ? zc_cv_num(b) : b.r;
        return zc_cv_float(ar + br);
    }
    if (a.w128 || b.w128) {  /* 128-bit add (Sprint 109) */
        a = zc_cv_promote128(a); b = zc_cv_promote128(b);
        uint64_t alo = (uint64_t)a.i, blo = (uint64_t)b.i;
        ZCConstVal r = zc_cv_int((int64_t)(alo + blo));
        r.hi = a.hi + b.hi + (alo + blo < alo);
        r.w128 = true;
        r.signed_ = a.signed_ && b.signed_;
        return r;
    }
    ZCConstVal r = zc_cv_int(a.i + b.i);
    r.signed_ = a.signed_ && b.signed_;
    return r;
}

ZCConstVal zc_cv_sub(ZCConstVal a, ZCConstVal b) {
    if (a.kind == ZC_CV_PTR && b.kind == ZC_CV_INT) {
        uint32_t esz = a.ptr_elem_size ? a.ptr_elem_size : 1;
        uint8_t *np = a.ptr ? (a.ptr - b.i * (int64_t)esz) : (uint8_t *)(uintptr_t)(-b.i * (int64_t)esz);
        return zc_cv_ptr(np, esz, a.ptr_elem_tag);
    }
    if (a.kind == ZC_CV_PTR && b.kind == ZC_CV_PTR) {
        int64_t esz = (int64_t)(a.ptr_elem_size ? a.ptr_elem_size : (b.ptr_elem_size ? b.ptr_elem_size : 1));
        ptrdiff_t diff = a.ptr - b.ptr;
        return zc_cv_int((int64_t)(diff / esz));
    }
    if (a.kind == ZC_CV_COMPLEX || b.kind == ZC_CV_COMPLEX) {
        double ar = (a.kind == ZC_CV_INT) ? zc_cv_num(a) : a.r;
        double ai = (a.kind == ZC_CV_COMPLEX) ? a.im : 0.0;
        double br = (b.kind == ZC_CV_INT) ? zc_cv_num(b) : b.r;
        double bi = (b.kind == ZC_CV_COMPLEX) ? b.im : 0.0;
        return zc_cv_complex(ar - br, ai - bi);
    }
    if (a.kind == ZC_CV_FLOAT || b.kind == ZC_CV_FLOAT) {
        double ar = (a.kind == ZC_CV_INT) ? zc_cv_num(a) : a.r;
        double br = (b.kind == ZC_CV_INT) ? zc_cv_num(b) : b.r;
        return zc_cv_float(ar - br);
    }
    if (a.w128 || b.w128) {  /* 128-bit sub (Sprint 109) */
        a = zc_cv_promote128(a); b = zc_cv_promote128(b);
        uint64_t alo = (uint64_t)a.i, blo = (uint64_t)b.i;
        ZCConstVal r = zc_cv_int((int64_t)(alo - blo));
        r.hi = a.hi - b.hi - (alo < blo);
        r.w128 = true;
        r.signed_ = a.signed_ && b.signed_;
        return r;
    }
    ZCConstVal r = zc_cv_int(a.i - b.i);
    r.signed_ = a.signed_ && b.signed_;
    return r;
}

ZCConstVal zc_cv_mul(ZCConstVal a, ZCConstVal b) {
    if (a.kind == ZC_CV_COMPLEX || b.kind == ZC_CV_COMPLEX) {
        double ar = (a.kind == ZC_CV_INT) ? zc_cv_num(a) : a.r;
        double ai = (a.kind == ZC_CV_COMPLEX) ? a.im : 0.0;
        double br = (b.kind == ZC_CV_INT) ? zc_cv_num(b) : b.r;
        double bi = (b.kind == ZC_CV_COMPLEX) ? b.im : 0.0;
        return zc_cv_complex(ar * br - ai * bi, ar * bi + ai * br);
    }
    if (a.kind == ZC_CV_FLOAT || b.kind == ZC_CV_FLOAT) {
        double ar = (a.kind == ZC_CV_INT) ? zc_cv_num(a) : a.r;
        double br = (b.kind == ZC_CV_INT) ? zc_cv_num(b) : b.r;
        return zc_cv_float(ar * br);
    }
    if (a.w128 || b.w128) {  /* low 128 bits of the 128x128 product (Sprint 109) */
        a = zc_cv_promote128(a); b = zc_cv_promote128(b);
        uint64_t alo = (uint64_t)a.i, ahi = a.hi;
        uint64_t blo = (uint64_t)b.i, bhi = b.hi;
        uint64_t lo = alo * blo;
        /* carry of alo*blo via 32-bit limbs (portable, no __int128) */
        uint64_t p0 = (alo & 0xFFFFFFFFu) * (blo & 0xFFFFFFFFu);
        uint64_t p1 = (alo & 0xFFFFFFFFu) * (blo >> 32);
        uint64_t p2 = (alo >> 32) * (blo & 0xFFFFFFFFu);
        uint64_t mid = (p0 >> 32) + (p1 & 0xFFFFFFFFu) + (p2 & 0xFFFFFFFFu);
        uint64_t c = (p1 >> 32) + (p2 >> 32) + (mid >> 32);
        uint64_t hi = ahi * blo + alo * bhi + c;  /* ahi*bhi overflows the low 128 bits */
        ZCConstVal r = zc_cv_int((int64_t)lo);
        r.hi = hi;
        r.w128 = true;
        r.signed_ = a.signed_ && b.signed_;
        return r;
    }
    ZCConstVal r = zc_cv_int(a.i * b.i);
    r.signed_ = a.signed_ && b.signed_;
    return r;
}

/* Unsigned 128/128 division via bitwise long division (compile-time only,
 * 128 iterations is fine). Quotient in (qlo,qhi), remainder in (rlo,rhi).
 * Sprint 109: 128-bit constant initializers. */
void zc_cv_udiv128(uint64_t alo, uint64_t ahi,
                              uint64_t blo, uint64_t bhi,
                              uint64_t *qlo, uint64_t *qhi,
                              uint64_t *rlo, uint64_t *rhi) {
    uint64_t rem_lo = 0, rem_hi = 0, ql = 0, qh = 0;
    for (int i = 0; i < 128; i++) {
        uint64_t bit = (i < 64) ? (ahi >> (63 - i)) : (alo >> (127 - i));
        rem_hi = (rem_hi << 1) | (rem_lo >> 63);
        rem_lo = (rem_lo << 1) | bit;
        if (rem_hi > bhi || (rem_hi == bhi && rem_lo >= blo)) {
            uint64_t old = rem_lo;
            rem_lo -= blo;
            if (old < blo) rem_hi--;
            if (i < 64) qh |= (1ULL << (63 - i));
            else        ql |= (1ULL << (127 - i));
        }
    }
    if (qlo) *qlo = ql;
    if (qhi) *qhi = qh;
    if (rlo) *rlo = rem_lo;
    if (rhi) *rhi = rem_hi;
}

ZCConstVal zc_cv_div(ZCConstVal a, ZCConstVal b) {
    if (a.kind == ZC_CV_COMPLEX || b.kind == ZC_CV_COMPLEX) {
        double ar = (a.kind == ZC_CV_INT) ? zc_cv_num(a) : a.r;
        double ai = (a.kind == ZC_CV_COMPLEX) ? a.im : 0.0;
        double br = (b.kind == ZC_CV_INT) ? zc_cv_num(b) : b.r;
        double bi = (b.kind == ZC_CV_COMPLEX) ? b.im : 0.0;
        double denom = br * br + bi * bi;
        if (denom == 0.0) return zc_cv_complex(0.0, 0.0);
        return zc_cv_complex((ar * br + ai * bi) / denom, (ai * br - ar * bi) / denom);
    }
    if (a.kind == ZC_CV_FLOAT || b.kind == ZC_CV_FLOAT) {
        double ar = (a.kind == ZC_CV_INT) ? zc_cv_num(a) : a.r;
        double br = (b.kind == ZC_CV_INT) ? zc_cv_num(b) : b.r;
        return zc_cv_float(br != 0.0 ? ar / br : 0.0);
    }
    if (a.w128 || b.w128) {  /* 128-bit div (Sprint 109) */
        a = zc_cv_promote128(a); b = zc_cv_promote128(b);
        uint64_t blo = (uint64_t)b.i, bhi = b.hi;
        if (blo == 0 && bhi == 0) {
            ZCConstVal r = zc_cv_int(0);
            r.w128 = true; r.hi = 0;
            return r;
        }
        bool aneg = zc_cv128_negative(a), bneg = zc_cv128_negative(b);
        ZCConstVal aa = aneg ? zc_cv128_neg(a) : a;
        ZCConstVal bb = bneg ? zc_cv128_neg(b) : b;
        uint64_t qlo, qhi;
        zc_cv_udiv128((uint64_t)aa.i, aa.hi, (uint64_t)bb.i, bb.hi, &qlo, &qhi, NULL, NULL);
        ZCConstVal r = zc_cv_int((int64_t)qlo);
        r.hi = qhi;
        r.w128 = true;
        if (aneg != bneg) r = zc_cv128_neg(r);
        r.signed_ = a.signed_ && b.signed_;
        return r;
    }
    if (!a.signed_ || !b.signed_) {
        ZCConstVal r = zc_cv_int(b.i != 0
            ? (int64_t)((uint64_t)a.i / (uint64_t)b.i) : 0);
        r.signed_ = false;
        return r;
    }
    return zc_cv_int(b.i != 0 ? a.i / b.i : 0);
}

ZCConstVal zc_cv_mod(ZCConstVal a, ZCConstVal b) {
    if (a.kind == ZC_CV_FLOAT || b.kind == ZC_CV_FLOAT) {
        /* Mirror the historical int-based float mod path. */
        return zc_cv_int(b.i != 0 ? a.i % b.i : 0);
    }
    if (a.w128 || b.w128) {  /* 128-bit mod, C99 truncation semantics (Sprint 109) */
        a = zc_cv_promote128(a); b = zc_cv_promote128(b);
        uint64_t blo = (uint64_t)b.i, bhi = b.hi;
        if (blo == 0 && bhi == 0) {
            ZCConstVal r = zc_cv_int(0);
            r.w128 = true; r.hi = 0;
            return r;
        }
        bool aneg = zc_cv128_negative(a), bneg = zc_cv128_negative(b);
        ZCConstVal aa = aneg ? zc_cv128_neg(a) : a;
        ZCConstVal bb = bneg ? zc_cv128_neg(b) : b;
        uint64_t qlo, qhi, rlo, rhi;
        zc_cv_udiv128((uint64_t)aa.i, aa.hi, (uint64_t)bb.i, bb.hi, &qlo, &qhi, &rlo, &rhi);
        ZCConstVal r = zc_cv_int((int64_t)rlo);
        r.hi = rhi;
        r.w128 = true;
        if (aneg) r = zc_cv128_neg(r);  /* sign follows the dividend */
        r.signed_ = a.signed_ && b.signed_;
        return r;
    }
    if (!a.signed_ || !b.signed_) {
        ZCConstVal r = zc_cv_int(b.i != 0
            ? (int64_t)((uint64_t)a.i % (uint64_t)b.i) : 0);
        r.signed_ = false;
        return r;
    }
    return zc_cv_int(b.i != 0 ? a.i % b.i : 0);
}

ZCConstVal zc_cv_eq(ZCConstVal a, ZCConstVal b) {
    if (a.kind == ZC_CV_COMPLEX || b.kind == ZC_CV_COMPLEX) {
        double ar = (a.kind == ZC_CV_INT) ? zc_cv_num(a) : a.r;
        double ai = (a.kind == ZC_CV_COMPLEX) ? a.im : 0.0;
        double br = (b.kind == ZC_CV_INT) ? zc_cv_num(b) : b.r;
        double bi = (b.kind == ZC_CV_COMPLEX) ? b.im : 0.0;
        return zc_cv_int((ar == br && ai == bi) ? 1 : 0);
    }
    if (a.kind == ZC_CV_FLOAT || b.kind == ZC_CV_FLOAT) {
        double ar = (a.kind == ZC_CV_INT) ? zc_cv_num(a) : a.r;
        double br = (b.kind == ZC_CV_INT) ? zc_cv_num(b) : b.r;
        return zc_cv_int(ar == br ? 1 : 0);
    }
    if (a.w128 || b.w128) {  /* 128-bit (Sprint 109) */
        a = zc_cv_promote128(a); b = zc_cv_promote128(b);
        return zc_cv_int((a.i == b.i && a.hi == b.hi) ? 1 : 0);
    }
    return zc_cv_int(a.i == b.i ? 1 : 0);
}

ZCConstVal zc_cv_ne(ZCConstVal a, ZCConstVal b) {
    ZCConstVal eq = zc_cv_eq(a, b);
    return zc_cv_int(eq.i ? 0 : 1);
}

ZCConstVal zc_cv_cmp(ZeroCCTokType op, ZCConstVal a, ZCConstVal b) {
    if (a.kind == ZC_CV_PTR || b.kind == ZC_CV_PTR) {
        uintptr_t ua = (uintptr_t)a.i;
        uintptr_t ub = (uintptr_t)b.i;
        int res = 0;
        if (op == TK_LT) res = (ua < ub);
        else if (op == TK_GT) res = (ua > ub);
        else if (op == TK_LE) res = (ua <= ub);
        else if (op == TK_GE) res = (ua >= ub);
        return zc_cv_int(res);
    }
    if (a.kind == ZC_CV_FLOAT || b.kind == ZC_CV_FLOAT || a.kind == ZC_CV_COMPLEX || b.kind == ZC_CV_COMPLEX) {
        double ar = (a.kind == ZC_CV_INT) ? zc_cv_num(a) : a.r;
        double br = (b.kind == ZC_CV_INT) ? zc_cv_num(b) : b.r;
        int res = 0;
        if (op == TK_LT) res = (ar < br);
        else if (op == TK_GT) res = (ar > br);
        else if (op == TK_LE) res = (ar <= br);
        else if (op == TK_GE) res = (ar >= br);
        return zc_cv_int(res);
    }
    if (a.w128 || b.w128) {  /* 128-bit relational (Sprint 109) */
        a = zc_cv_promote128(a); b = zc_cv_promote128(b);
        bool aneg = zc_cv128_negative(a), bneg = zc_cv128_negative(b);
        int res = 0;
        if (aneg != bneg) {
            /* Opposite signs: order follows the sign. */
            int cmp = aneg ? -1 : 1;
            if (op == TK_LT) res = (cmp < 0);
            else if (op == TK_GT) res = (cmp > 0);
            else if (op == TK_LE) res = (cmp <= 0);
            else if (op == TK_GE) res = (cmp >= 0);
        } else {
            /* Same sign (or unsigned): two's-complement order == unsigned order. */
            int cmp = (a.hi < b.hi) ? -1 : (a.hi > b.hi) ? 1 : (a.i < b.i ? -1 : (a.i > b.i ? 1 : 0));
            if (op == TK_LT) res = (cmp < 0);
            else if (op == TK_GT) res = (cmp > 0);
            else if (op == TK_LE) res = (cmp <= 0);
            else if (op == TK_GE) res = (cmp >= 0);
        }
        return zc_cv_int(res);
    }
    int res = 0;
    if (!a.signed_ || !b.signed_) {
        uint64_t left = (uint64_t)a.i, right = (uint64_t)b.i;
        if (op == TK_LT) res = (left < right);
        else if (op == TK_GT) res = (left > right);
        else if (op == TK_LE) res = (left <= right);
        else if (op == TK_GE) res = (left >= right);
    } else {
        int64_t left = a.i, right = b.i;
        if (op == TK_LT) res = (left < right);
        else if (op == TK_GT) res = (left > right);
        else if (op == TK_LE) res = (left <= right);
        else if (op == TK_GE) res = (left >= right);
    }
    return zc_cv_int(res);
}

/* Typed integer folding (C99 6.3.1): when both operands' C types are known,
 * arithmetic happens in the converted type and wraps to it. Values whose type
 * is unknown (TYPE_VOID) keep the untyped 64-bit folding. */
bool zc_cv_typed(ZCConstVal v) {
    return v.kind == ZC_CV_INT && !v.w128 &&
           v.int_tag >= TYPE_BOOL && v.int_tag <= TYPE_UINT64;
}

static uint8_t zc_cv_promoted(uint8_t tag) {
    return tag < TYPE_INT32 ? TYPE_INT32 : tag;
}

static uint8_t zc_cv_common(uint8_t a, uint8_t b) {
    a = zc_cv_promoted(a);
    b = zc_cv_promoted(b);
    /* Tags are widths: a 64-bit signed type holds every uint32 value. */
    if (a == TYPE_UINT64 || b == TYPE_UINT64) return TYPE_UINT64;
    if (a == TYPE_INT64 || b == TYPE_INT64) return TYPE_INT64;
    if (a == TYPE_UINT32 || b == TYPE_UINT32) return TYPE_UINT32;
    return TYPE_INT32;
}

static ZCConstVal zc_cv_wrap(uint64_t bits, uint8_t tag) {
    if (tag == TYPE_INT32) bits = (uint64_t)(int64_t)(int32_t)(uint32_t)bits;
    else if (tag == TYPE_UINT32) bits = (uint32_t)bits;
    ZCConstVal r = zc_cv_int((int64_t)bits);
    r.signed_ = tag == TYPE_INT32 || tag == TYPE_INT64;
    r.int_tag = tag;
    return r;
}

ZCConstVal zc_cv_typed_unary(ZeroCCTokType op, ZCConstVal v) {
    uint64_t x = (uint64_t)v.i;
    return zc_cv_wrap(op == TK_MINUS ? 0 - x : op == TK_TILDE ? ~x : x,
                      zc_cv_promoted(v.int_tag));
}

/* The value of `cond ? a : b`, in the arms' common type. */
ZCConstVal zc_cv_typed_arm(ZCConstVal chosen, ZCConstVal a, ZCConstVal b) {
    return zc_cv_wrap((uint64_t)chosen.i, zc_cv_common(a.int_tag, b.int_tag));
}

ZCConstVal zc_cv_typed_binop(ZeroCCTokType op, ZCConstVal a, ZCConstVal b) {
    bool shift = op == TK_SHL || op == TK_SHR;
    uint8_t tag = shift ? zc_cv_promoted(a.int_tag) : zc_cv_common(a.int_tag, b.int_tag);
    ZCConstVal l = zc_cv_wrap((uint64_t)a.i, tag);
    ZCConstVal r = shift ? b : zc_cv_wrap((uint64_t)b.i, tag);
    uint64_t x = (uint64_t)l.i, y = (uint64_t)r.i;
    bool sg = l.signed_;
    if (op == TK_EQ || op == TK_NE)
        return zc_cv_wrap((x == y) == (op == TK_EQ), TYPE_INT32);
    if (op == TK_LT || op == TK_GT || op == TK_LE || op == TK_GE) {
        bool lt = sg ? l.i < r.i : x < y;
        bool gt = sg ? l.i > r.i : x > y;
        bool res = op == TK_LT ? lt : op == TK_GT ? gt : op == TK_LE ? !gt : !lt;
        return zc_cv_wrap(res, TYPE_INT32);
    }
    unsigned n = (unsigned)y & 63;
    bool by_minus_one = sg && r.i == -1;
    uint64_t v = 0;
    switch (op) {
        case TK_PLUS:  v = x + y; break;
        case TK_MINUS: v = x - y; break;
        case TK_STAR:  v = x * y; break;
        case TK_SLASH:
            v = !y ? 0 : by_minus_one ? 0 - x : sg ? (uint64_t)(l.i / r.i) : x / y;
            break;
        case TK_PERCENT:
            v = !y || by_minus_one ? 0 : sg ? (uint64_t)(l.i % r.i) : x % y;
            break;
        case TK_AMP:   v = x & y; break;
        case TK_PIPE:  v = x | y; break;
        case TK_CARET: v = x ^ y; break;
        case TK_SHL:   v = x << n; break;
        case TK_SHR:   v = sg ? (uint64_t)(l.i >> n) : x >> n; break;
        default: break;
    }
    return zc_cv_wrap(v, tag);
}
