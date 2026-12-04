/* dec_fold.h — compile-time decimal floating point for static
 * initializers: a faithful port of zero_rt/core/soft_decimal.c's
 * cores (decode/encode, add/sub/mul/div, packing, binary->decimal)
 * renamed zc_df_*, so a decimal constant expression folds with
 * exactly the semantics — and the rounding — of the runtime
 * __bid_* helpers. Kept in sync with soft_decimal.c by construction
 * (extracted from it); the runtime file remains the reference.
 *
 * Entry points used by the init_common.c evaluator:
 *   zc_df_decode{32,64,128} / zc_df_encode{32,64,128}
 *   zc_df_addsub / zc_df_mul / zc_df_div (per-format cores)
 *   zc_df_convert (width conversion), zc_df_from_u64,
 *   zc_df_from_double_bits / zc_df_from_float_bits (exact),
 *   zc_df_fix_i64 / zc_df_fix_u64 (via zc_df_fix_mag),
 *   zc_df_to_double (exact decimal expansion through strtod). */
#ifndef ZERO_CC_PARSER_DEC_FOLD_H
#define ZERO_CC_PARSER_DEC_FOLD_H

#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    int p;          /* significand digits: 7 / 16 / 34 */
    int bias;       /* exponent bias: 101 / 398 / 6176 */
    int emax;       /* max scientific exponent */
    int emin;       /* min scientific exponent */
} ZcDfFmt;

static const ZcDfFmt ZC_DF_FMT32  = { 7, 101, 96, -95 };
static const ZcDfFmt ZC_DF_FMT64  = { 16, 398, 384, -383 };
static const ZcDfFmt ZC_DF_FMT128 = { 34, 6176, 6144, -6143 };

enum { ZC_DF_FIN = 0, ZC_DF_INF = 1, ZC_DF_NAN = 2 };

typedef struct {
    int sign;                 /* 0/1 */
    int cls;                  /* ZC_DF_FIN / ZC_DF_INF / ZC_DF_NAN */
    int snan;                 /* NaN is signaling */
    int exp;                  /* coefficient exponent (finite) */
    unsigned __int128 coef;   /* < 10^p for finite; payload for NaN */
} ZcDfVal;
static const unsigned __int128 ZC_DF_POW10[39] = {
    (unsigned __int128)1ULL,
    (unsigned __int128)10ULL,
    (unsigned __int128)100ULL,
    (unsigned __int128)1000ULL,
    (unsigned __int128)10000ULL,
    (unsigned __int128)100000ULL,
    (unsigned __int128)1000000ULL,
    (unsigned __int128)10000000ULL,
    (unsigned __int128)100000000ULL,
    (unsigned __int128)1000000000ULL,
    (unsigned __int128)10000000000ULL,
    (unsigned __int128)100000000000ULL,
    (unsigned __int128)1000000000000ULL,
    (unsigned __int128)10000000000000ULL,
    (unsigned __int128)100000000000000ULL,
    (unsigned __int128)1000000000000000ULL,
    (unsigned __int128)10000000000000000ULL,
    (unsigned __int128)100000000000000000ULL,
    (unsigned __int128)1000000000000000000ULL,
    (unsigned __int128)10000000000000000000ULL,
    (unsigned __int128)10000000000000000000ULL * 10ULL,
    (unsigned __int128)10000000000000000000ULL * 100ULL,
    (unsigned __int128)10000000000000000000ULL * 1000ULL,
    (unsigned __int128)10000000000000000000ULL * 10000ULL,
    (unsigned __int128)10000000000000000000ULL * 100000ULL,
    (unsigned __int128)10000000000000000000ULL * 1000000ULL,
    (unsigned __int128)10000000000000000000ULL * 10000000ULL,
    (unsigned __int128)10000000000000000000ULL * 100000000ULL,
    (unsigned __int128)10000000000000000000ULL * 1000000000ULL,
    (unsigned __int128)10000000000000000000ULL * 10000000000ULL,
    (unsigned __int128)10000000000000000000ULL * 100000000000ULL,
    (unsigned __int128)10000000000000000000ULL * 1000000000000ULL,
    (unsigned __int128)10000000000000000000ULL * 10000000000000ULL,
    (unsigned __int128)10000000000000000000ULL * 100000000000000ULL,
    (unsigned __int128)10000000000000000000ULL * 1000000000000000ULL,
    (unsigned __int128)10000000000000000000ULL * 10000000000000000ULL,
    (unsigned __int128)10000000000000000000ULL * 100000000000000000ULL,
    (unsigned __int128)10000000000000000000ULL * 1000000000000000000ULL,
    (unsigned __int128)10000000000000000000ULL * 10000000000000000000ULL,
};
#define ZC_DF_BN_LIMBS 12
typedef struct { uint32_t d[ZC_DF_BN_LIMBS]; } ZcDfBn;
static int zc_df_ndigits(unsigned __int128 v) {
    int lo = 0, hi = 38;
    if (v == 0) return 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) >> 1;
        if (ZC_DF_POW10[mid] <= v) lo = mid; else hi = mid - 1;
    }
    return lo + 1;
}
static void zc_df_bn_from_u128(ZcDfBn *b, unsigned __int128 v) {
    for (int i = 0; i < ZC_DF_BN_LIMBS; i++) {
        b->d[i] = (uint32_t)(v % 1000000000u);
        v /= 1000000000u;
    }
}
static int zc_df_bn_is_zero(const ZcDfBn *b) {
    for (int i = 0; i < ZC_DF_BN_LIMBS; i++) if (b->d[i]) return 0;
    return 1;
}
static int zc_df_bn_ndigits(const ZcDfBn *b) {
    int i = ZC_DF_BN_LIMBS - 1;
    while (i > 0 && b->d[i] == 0) i--;
    if (b->d[i] == 0) return 1;
    int n = i * 9;
    uint32_t t = b->d[i];
    while (t) { n++; t /= 10; }
    return n;
}
static void zc_df_bn_mul_pow10(ZcDfBn *b, int k) {
    while (k >= 9) {
        uint32_t carry = 0;
        for (int i = 0; i < ZC_DF_BN_LIMBS; i++) {
            uint32_t nv = b->d[i];
            b->d[i] = carry;
            carry = nv;
        }
        k -= 9;
    }
    if (k) {
        uint32_t m = 1;
        while (k--) m *= 10u;
        uint64_t carry = 0;
        for (int i = 0; i < ZC_DF_BN_LIMBS; i++) {
            uint64_t cur = (uint64_t)b->d[i] * m + carry;
            b->d[i] = (uint32_t)(cur % 1000000000u);
            carry = cur / 1000000000u;
        }
    }
}
static void zc_df_bn_add(ZcDfBn *r, const ZcDfBn *a, const ZcDfBn *b) {
    uint64_t carry = 0;
    for (int i = 0; i < ZC_DF_BN_LIMBS; i++) {
        uint64_t cur = (uint64_t)a->d[i] + b->d[i] + carry;
        r->d[i] = (uint32_t)(cur % 1000000000u);
        carry = cur / 1000000000u;
    }
}
static void zc_df_bn_sub(ZcDfBn *r, const ZcDfBn *a, const ZcDfBn *b) {
    int64_t borrow = 0;
    for (int i = 0; i < ZC_DF_BN_LIMBS; i++) {
        int64_t cur = (int64_t)a->d[i] - (int64_t)b->d[i] - borrow;
        if (cur < 0) { cur += 1000000000; borrow = 1; } else borrow = 0;
        r->d[i] = (uint32_t)cur;
    }
}
static int zc_df_bn_cmp(const ZcDfBn *a, const ZcDfBn *b) {
    for (int i = ZC_DF_BN_LIMBS - 1; i >= 0; i--) {
        if (a->d[i] != b->d[i]) return a->d[i] > b->d[i] ? 1 : -1;
    }
    return 0;
}
static void zc_df_bn_mul(ZcDfBn *r, const ZcDfBn *a, const ZcDfBn *b) {
    uint64_t acc[ZC_DF_BN_LIMBS];
    for (int i = 0; i < ZC_DF_BN_LIMBS; i++) acc[i] = 0;
    for (int i = 0; i < ZC_DF_BN_LIMBS; i++) {
        if (!a->d[i]) continue;
        for (int j = 0; j + i < ZC_DF_BN_LIMBS; j++) {
            acc[i + j] += (uint64_t)a->d[i] * b->d[j];
        }
    }
    uint64_t carry = 0;
    for (int i = 0; i < ZC_DF_BN_LIMBS; i++) {
        uint64_t cur = acc[i] + carry;
        r->d[i] = (uint32_t)(cur % 1000000000u);
        carry = cur / 1000000000u;
    }
}
static int zc_df_bn_drop_digit(ZcDfBn *b) {
    uint32_t rem = 0;
    for (int i = ZC_DF_BN_LIMBS - 1; i >= 0; i--) {
        uint64_t cur = (uint64_t)rem * 1000000000u + b->d[i];
        b->d[i] = (uint32_t)(cur / 10);
        rem = (uint32_t)(cur % 10);
    }
    return (int)rem;
}
static unsigned __int128 zc_df_bn_to_u128(const ZcDfBn *b) {
    unsigned __int128 v = 0;
    for (int i = ZC_DF_BN_LIMBS - 1; i >= 0; i--)
        v = v * 1000000000u + b->d[i];
    return v;
}
static ZcDfVal zc_df_pack_bn(const ZcDfFmt *f, int sign, ZcDfBn *coef, int exp,
                          int sticky, int pref_exp) {
    ZcDfVal r;
    r.sign = sign; r.cls = ZC_DF_FIN; r.snan = 0; r.coef = 0;
    int etiny = f->emin - (f->p - 1);
    if (zc_df_bn_is_zero(coef)) {
        int e = pref_exp;
        int emaxc = f->emax - (f->p - 1);
        if (e < etiny) e = etiny;
        if (e > emaxc) e = emaxc;
        r.exp = e;
        return r;
    }
    int digits = zc_df_bn_ndigits(coef);
    /* Preferred-exponent padding: an exact result with fewer than p
     * digits is expressed at the preferred exponent when that only
     * costs trailing zeros (0.1 + 0e-398 is stored as 10^15 x 10^-16,
     * the exact sum at the preferred exponent -398 rounded to p
     * digits — not in the operand's own cohort). */
    if (digits < f->p && exp > pref_exp) {
        int pad = f->p - digits;
        if (pad > exp - pref_exp) pad = exp - pref_exp;
        if (pad > 0) {
            zc_df_bn_mul_pow10(coef, pad);
            exp -= pad;
            digits += pad;
        }
    }
    /* Drop digits while the exponent is below etiny or the coefficient
     * has more than p digits. Drops run least-significant first, so the
     * LAST dropped digit is the one adjacent to the kept part (top) and
     * every earlier dropped digit folds into rest. */
    int top = -1, rest = sticky;
    while (digits > f->p || exp < etiny) {
        int d = zc_df_bn_drop_digit(coef);
        exp++;
        digits--;
        if (top > 0) rest = 1;
        top = d;
        if (zc_df_bn_is_zero(coef)) break;
    }
    unsigned __int128 c = zc_df_bn_to_u128(coef);
    /* If the coefficient dropped to zero before the exponent reached
     * etiny, the value is under a tenth of the smallest quantum and
     * rounds to zero unconditionally — the tracked top digit sat far
     * below the rounding position. */
    if (c == 0 && exp < etiny) top = 0;
    int up = 0;
    if (top > 5) up = 1;
    else if (top == 5 && (rest || (c & 1))) up = 1;
    if (up) {
        c += 1;
        if (c >= ZC_DF_POW10[f->p]) { c /= 10; exp++; }
    }
    if (c == 0) { /* rounded to zero from a subnormal-side value */
        r.exp = etiny;
        return r;
    }
    /* Overflow: scientific exponent above emax -> infinity (RNE). */
    int sci = exp + zc_df_ndigits(c) - 1;
    if (sci > f->emax) {
        r.cls = ZC_DF_INF;
        r.exp = 0;
        return r;
    }
    /* The coefficient exponent itself caps at emax-(p-1): above that
     * the biased field would collide with the form-B marker bits.
     * Pad with trailing zeros (the sci check above guarantees the
     * padded coefficient still fits in p digits). */
    int emaxc = f->emax - (f->p - 1);
    if (exp > emaxc) {
        c *= ZC_DF_POW10[exp - emaxc];
        exp = emaxc;
    }
    r.coef = c;
    r.exp = exp;
    return r;
}
static ZcDfVal zc_df_pack_u128(const ZcDfFmt *f, int sign, unsigned __int128 c,
                            int exp, int sticky, int pref_exp) {
    ZcDfBn b;
    zc_df_bn_from_u128(&b, c);
    return zc_df_pack_bn(f, sign, &b, exp, sticky, pref_exp);
}
static ZcDfVal zc_df_make_nan(int sign, const ZcDfVal *src) {
    ZcDfVal r;
    r.sign = sign; r.cls = ZC_DF_NAN; r.snan = 0; r.exp = 0;
    r.coef = src ? src->coef : 0;
    return r;
}
static ZcDfVal zc_df_make_inf(int sign) {
    ZcDfVal r;
    r.sign = sign; r.cls = ZC_DF_INF; r.snan = 0; r.exp = 0; r.coef = 0;
    return r;
}
static ZcDfVal zc_df_decode32(uint32_t b) {
    ZcDfVal v;
    v.sign = (int)(b >> 31);
    v.cls = ZC_DF_FIN; v.snan = 0; v.coef = 0; v.exp = 0;
    uint32_t comb = (b >> 26) & 0x1F;
    if (comb == 0x1E) { v.cls = ZC_DF_INF; return v; }
    if (comb == 0x1F) {
        v.cls = ZC_DF_NAN;
        v.snan = (int)((b >> 25) & 1);
        v.coef = b & 0x7FFFFFu;
        if (v.coef >= ZC_DF_POW10[7]) v.coef = 0;
        return v;
    }
    if (((b >> 29) & 3) == 3) {
        v.exp = (int)((b >> 21) & 0xFF) - ZC_DF_FMT32.bias;
        v.coef = (unsigned __int128)(1u << 23) + (b & 0x1FFFFFu);
    } else {
        v.exp = (int)((b >> 23) & 0xFF) - ZC_DF_FMT32.bias;
        v.coef = b & 0x7FFFFFu;
    }
    if (v.coef >= ZC_DF_POW10[7]) { v.coef = 0; } /* non-canonical -> zero */
    return v;
}
static uint32_t zc_df_encode32(const ZcDfVal *v) {
    uint32_t sign = (uint32_t)v->sign << 31;
    if (v->cls == ZC_DF_INF) return sign | 0x78000000u;
    if (v->cls == ZC_DF_NAN)
        return sign | (v->snan ? 0x7E000000u : 0x7C000000u) |
               (uint32_t)(v->coef & 0x7FFFFFu);
    uint32_t e = (uint32_t)(v->exp + ZC_DF_FMT32.bias);
    if (v->coef < (unsigned __int128)(1u << 23))
        return sign | (e << 23) | (uint32_t)v->coef;
    return sign | 0x60000000u | (e << 21) |
           (uint32_t)(v->coef - (unsigned __int128)(1u << 23));
}
static ZcDfVal zc_df_decode64(uint64_t b) {
    ZcDfVal v;
    v.sign = (int)(b >> 63);
    v.cls = ZC_DF_FIN; v.snan = 0; v.coef = 0; v.exp = 0;
    uint32_t comb = (uint32_t)((b >> 58) & 0x1F);
    if (comb == 0x1E) { v.cls = ZC_DF_INF; return v; }
    if (comb == 0x1F) {
        v.cls = ZC_DF_NAN;
        v.snan = (int)((b >> 57) & 1);
        v.coef = (unsigned __int128)(b & 0x1FFFFFFFFFFFFFULL);
        if (v.coef >= ZC_DF_POW10[16]) v.coef = 0;
        return v;
    }
    if (((b >> 61) & 3) == 3) {
        v.exp = (int)((b >> 51) & 0x3FF) - ZC_DF_FMT64.bias;
        v.coef = ((unsigned __int128)1 << 53) + (b & 0x7FFFFFFFFFFFFULL);
    } else {
        v.exp = (int)((b >> 53) & 0x3FF) - ZC_DF_FMT64.bias;
        v.coef = b & 0x1FFFFFFFFFFFFFULL;
    }
    if (v.coef >= ZC_DF_POW10[16]) { v.coef = 0; }
    return v;
}
static uint64_t zc_df_encode64(const ZcDfVal *v) {
    uint64_t sign = (uint64_t)v->sign << 63;
    if (v->cls == ZC_DF_INF) return sign | 0x7800000000000000ULL;
    if (v->cls == ZC_DF_NAN)
        return sign | (v->snan ? 0x7E00000000000000ULL : 0x7C00000000000000ULL) |
               (uint64_t)(v->coef & 0x1FFFFFFFFFFFFFULL);
    uint64_t e = (uint64_t)(v->exp + ZC_DF_FMT64.bias);
    if (v->coef < ((unsigned __int128)1 << 53))
        return sign | (e << 53) | (uint64_t)v->coef;
    return sign | 0x6000000000000000ULL | (e << 51) |
           (uint64_t)(v->coef - ((unsigned __int128)1 << 53));
}
typedef struct { uint64_t lo, hi; } ZcDfBits128;
static ZcDfVal zc_df_decode128(ZcDfBits128 b) {
    ZcDfVal v;
    v.sign = (int)(b.hi >> 63);
    v.cls = ZC_DF_FIN; v.snan = 0; v.coef = 0; v.exp = 0;
    uint32_t comb = (uint32_t)((b.hi >> 58) & 0x1F);
    if (comb == 0x1E) { v.cls = ZC_DF_INF; return v; }
    if (comb == 0x1F) {
        v.cls = ZC_DF_NAN;
        v.snan = (int)((b.hi >> 57) & 1);
        v.coef = ((unsigned __int128)(b.hi & 0x1FFFFFFFFFFFFULL) << 64) | b.lo;
        if (v.coef >= ZC_DF_POW10[34]) v.coef = 0;
        return v;
    }
    if (((b.hi >> 61) & 3) == 3) {
        v.exp = (int)((b.hi >> 47) & 0x3FFF) - ZC_DF_FMT128.bias;
        v.coef = (((unsigned __int128)1) << 113) +
                 (((unsigned __int128)(b.hi & 0x7FFFFFFFFFFULL) << 64) | b.lo);
    } else {
        v.exp = (int)((b.hi >> 49) & 0x3FFF) - ZC_DF_FMT128.bias;
        v.coef = ((unsigned __int128)(b.hi & 0x1FFFFFFFFFFFFULL) << 64) | b.lo;
    }
    if (v.coef >= ZC_DF_POW10[34]) { v.coef = 0; }
    return v;
}
static ZcDfBits128 zc_df_encode128(const ZcDfVal *v) {
    ZcDfBits128 r;
    uint64_t sign = (uint64_t)v->sign << 63;
    if (v->cls == ZC_DF_INF) { r.hi = sign | 0x7800000000000000ULL; r.lo = 0; return r; }
    if (v->cls == ZC_DF_NAN) {
        r.hi = sign | (v->snan ? 0x7E00000000000000ULL : 0x7C00000000000000ULL) |
               (uint64_t)(v->coef >> 64);
        r.lo = (uint64_t)v->coef;
        return r;
    }
    uint64_t e = (uint64_t)(v->exp + ZC_DF_FMT128.bias);
    if (v->coef < (((unsigned __int128)1) << 113)) {
        r.hi = sign | (e << 49) | (uint64_t)(v->coef >> 64);
        r.lo = (uint64_t)v->coef;
    } else {
        unsigned __int128 cont = v->coef - (((unsigned __int128)1) << 113);
        r.hi = sign | 0x6000000000000000ULL | (e << 47) | (uint64_t)(cont >> 64);
        r.lo = (uint64_t)cont;
    }
    return r;
}
static ZcDfVal zc_df_addsub(const ZcDfFmt *f, ZcDfVal a, ZcDfVal b, int sub) {
    if (b.cls == ZC_DF_FIN || b.cls == ZC_DF_INF) b.sign ^= sub;
    if (a.cls == ZC_DF_NAN) return zc_df_make_nan(a.sign, &a);
    if (b.cls == ZC_DF_NAN) return zc_df_make_nan(b.sign, &b);
    if (a.cls == ZC_DF_INF && b.cls == ZC_DF_INF)
        return a.sign == b.sign ? a : zc_df_make_nan(0, NULL);
    if (a.cls == ZC_DF_INF) return a;
    if (b.cls == ZC_DF_INF) return b;
    int pref = a.exp < b.exp ? a.exp : b.exp;
    /* Zero operands: the exact sum is the other operand's value (or
     * zero), but the cohort follows the preferred exponent and the
     * sign follows the zero rules — pack handles both. */
    if (a.coef == 0 || b.coef == 0) {
        if (a.coef == 0 && b.coef == 0) {
            ZcDfVal r;
            r.sign = (a.sign == b.sign) ? a.sign : 0;
            r.cls = ZC_DF_FIN; r.snan = 0; r.coef = 0;
            int etiny = f->emin - (f->p - 1);
            int emaxc = f->emax - (f->p - 1);
            r.exp = pref < etiny ? etiny : (pref > emaxc ? emaxc : pref);
            return r;
        }
        const ZcDfVal *nz = a.coef ? &a : &b;
        return zc_df_pack_u128(f, nz->sign, nz->coef, nz->exp, 0, pref);
    }
    /* Align to the smaller exponent. If the exponents differ by more
     * than the bignum can hold, the larger-exponent operand's digits
     * stand and the other contributes only stickiness. */
    int e = pref;
    int da = a.exp - e, db = b.exp - e; /* one of them is 0 */
    if (da > 70 || db > 70) {
        /* Too far apart for the bignum: the larger-exponent operand
         * stands (the other contributes only stickiness), unless it is
         * zero, in which case the smaller operand is the exact sum. */
        const ZcDfVal *big = da ? &a : &b;
        const ZcDfVal *small = da ? &b : &a;
        if (big->coef == 0) return *small;
        ZcDfBn bn;
        zc_df_bn_from_u128(&bn, big->coef);
        return zc_df_pack_bn(f, big->sign, &bn, big->exp, small->coef != 0, pref);
    }
    ZcDfBn ba, bb, br;
    zc_df_bn_from_u128(&ba, a.coef);
    zc_df_bn_from_u128(&bb, b.coef);
    if (da) zc_df_bn_mul_pow10(&ba, da);
    if (db) zc_df_bn_mul_pow10(&bb, db);
    int sign;
    if (a.sign == b.sign) {
        zc_df_bn_add(&br, &ba, &bb);
        sign = a.sign;
    } else {
        int cmp = zc_df_bn_cmp(&ba, &bb);
        if (cmp == 0) {
            ZcDfVal r;
            r.sign = 0; r.cls = ZC_DF_FIN; r.snan = 0; r.coef = 0;
            int etiny = f->emin - (f->p - 1);
            int emaxc = f->emax - (f->p - 1);
            r.exp = pref < etiny ? etiny : (pref > emaxc ? emaxc : pref);
            return r;
        }
        if (cmp > 0) { zc_df_bn_sub(&br, &ba, &bb); sign = a.sign; }
        else { zc_df_bn_sub(&br, &bb, &ba); sign = b.sign; }
    }
    return zc_df_pack_bn(f, sign, &br, e, 0, pref);
}
static ZcDfVal zc_df_mul(const ZcDfFmt *f, ZcDfVal a, ZcDfVal b) {
    if (a.cls == ZC_DF_NAN) return zc_df_make_nan(a.sign, &a);
    if (b.cls == ZC_DF_NAN) return zc_df_make_nan(b.sign, &b);
    int sign = a.sign ^ b.sign;
    if (a.cls == ZC_DF_INF || b.cls == ZC_DF_INF) {
        if ((a.cls == ZC_DF_FIN && a.coef == 0) || (b.cls == ZC_DF_FIN && b.coef == 0))
            return zc_df_make_nan(0, NULL);
        return zc_df_make_inf(sign);
    }
    int pref = a.exp + b.exp;
    ZcDfBn ba, bb, br;
    zc_df_bn_from_u128(&ba, a.coef);
    zc_df_bn_from_u128(&bb, b.coef);
    zc_df_bn_mul(&br, &ba, &bb);
    return zc_df_pack_bn(f, sign, &br, pref, 0, pref);
}
static ZcDfVal zc_df_div(const ZcDfFmt *f, ZcDfVal a, ZcDfVal b) {
    if (a.cls == ZC_DF_NAN) return zc_df_make_nan(a.sign, &a);
    if (b.cls == ZC_DF_NAN) return zc_df_make_nan(b.sign, &b);
    int sign = a.sign ^ b.sign;
    if (a.cls == ZC_DF_INF && b.cls == ZC_DF_INF) return zc_df_make_nan(0, NULL);
    if (a.cls == ZC_DF_INF) return zc_df_make_inf(sign);
    if (b.cls == ZC_DF_INF) {
        ZcDfVal r; r.sign = sign; r.cls = ZC_DF_FIN; r.snan = 0; r.coef = 0;
        r.exp = f->emin - (f->p - 1);
        return r;
    }
    if (b.coef == 0) {
        if (a.coef == 0) return zc_df_make_nan(0, NULL);
        return zc_df_make_inf(sign);
    }
    int pref = a.exp - b.exp;
    if (a.coef == 0) {
        ZcDfVal r; r.sign = sign; r.cls = ZC_DF_FIN; r.snan = 0; r.coef = 0;
        int etiny = f->emin - (f->p - 1);
        int emaxc = f->emax - (f->p - 1);
        r.exp = pref < etiny ? etiny : (pref > emaxc ? emaxc : pref);
        return r;
    }
    /* Long division generating the decimal digits of a.coef / b.coef.
     * Normalize so num/den is in [1, 10): exp_ms is the decimal
     * exponent of the quotient's most significant digit. Intermediates
     * stay below 10^35, safely inside unsigned __int128. */
    unsigned __int128 num = a.coef, den = b.coef;
    int exp_ms = pref;
    while (num < den) { num *= 10; exp_ms--; }
    while (num >= den * 10) { den *= 10; exp_ms++; }
    unsigned __int128 q = 0;
    int qdigits = 0;
    for (;;) {
        unsigned int digit = (unsigned int)(num / den);
        num = (num % den) * 10;
        q = q * 10 + digit;
        qdigits++;
        if (qdigits >= f->p + 2 || num == 0) break;
    }
    int sticky = num != 0;
    int qexp = exp_ms - (qdigits - 1);
    return zc_df_pack_u128(f, sign, q, qexp, sticky, pref);
}
static int zc_df_fix_mag(ZcDfVal v, unsigned __int128 *mag) {
    if (v.coef == 0) { *mag = 0; return 1; }
    if (v.exp >= 0) {
        if (zc_df_ndigits(v.coef) + v.exp > 20) return 0;
        *mag = v.coef * ZC_DF_POW10[v.exp];
        return 1;
    }
    if (-v.exp > 38) { *mag = 0; return 1; }
    *mag = v.coef / ZC_DF_POW10[-v.exp];
    return 1;
}
static ZcDfVal zc_df_from_u64(const ZcDfFmt *f, uint64_t x, int sign) {
    return zc_df_pack_u128(f, sign, x, 0, 0, 0);
}
static ZcDfVal zc_df_convert(const ZcDfFmt *dst, ZcDfVal v) {
    if (v.cls != ZC_DF_FIN) {
        ZcDfVal r = v;
        if (r.cls == ZC_DF_NAN) r.snan = 0;
        return r;
    }
    return zc_df_pack_u128(dst, v.sign, v.coef, v.exp, 0, v.exp);
}
static void zc_df_bn_mul_small_cap(ZcDfBn *b, uint32_t m, int *dropped, int *sticky) {
    uint32_t thresh = 1000000000u / m;
    if (b->d[ZC_DF_BN_LIMBS - 1] >= thresh) {
        if (b->d[0] != 0) *sticky = 1;
        for (int i = 0; i + 1 < ZC_DF_BN_LIMBS; i++) b->d[i] = b->d[i + 1];
        b->d[ZC_DF_BN_LIMBS - 1] = 0;
        *dropped += 9;
    }
    uint32_t carry = 0;
    for (int i = 0; i < ZC_DF_BN_LIMBS; i++) {
        uint64_t cur = (uint64_t)b->d[i] * m + carry;
        b->d[i] = (uint32_t)(cur % 1000000000u);
        carry = (uint32_t)(cur / 1000000000u);
    }
}
static ZcDfVal zc_df_from_binary(const ZcDfFmt *f, int sign, uint64_t m, int e) {
    ZcDfBn b;
    zc_df_bn_from_u128(&b, m);
    int dropped = 0, sticky = 0;
    int exp10;
    if (e >= 0) {
        for (int i = 0; i < e; i++) zc_df_bn_mul_small_cap(&b, 2, &dropped, &sticky);
        exp10 = dropped;
    } else {
        for (int i = 0; i < -e; i++) zc_df_bn_mul_small_cap(&b, 5, &dropped, &sticky);
        exp10 = e + dropped;
    }
    /* libgcc cohort rule for binary->decimal: when the exact
     * expansion is fully in the bignum, strip its trailing zeros
     * (0.25 -> coef 25 exp -2); a positive remaining exponent is
     * appended back (integer values keep their integer form: 100.0
     * -> coef 100 exp 0, and 1e16 -> coef 10^15 exp 1 once the
     * appended form rounds to p digits). Appending is capped at
     * p + 1 digits: zc_df_pack_bn's drop loop then reproduces the
     * rounding of the fully appended form exactly. */
    if (!dropped && !sticky) {
        while (!zc_df_bn_is_zero(&b) && b.d[0] % 10 == 0) {
            zc_df_bn_drop_digit(&b);
            exp10++;
        }
        if (exp10 > 0) {
            int room = f->p + 1 - zc_df_bn_ndigits(&b);
            int a = exp10 < room ? exp10 : room;
            if (a > 0) {
                zc_df_bn_mul_pow10(&b, a);
                exp10 -= a;
            }
        }
    }
    return zc_df_pack_bn(f, sign, &b, exp10, sticky, exp10);
}
static ZcDfVal zc_df_from_double_bits(const ZcDfFmt *f, double x) {
    uint64_t bits;
    memcpy(&bits, &x, 8);
    int sign = (int)(bits >> 63);
    int be = (int)((bits >> 52) & 0x7FF);
    uint64_t frac = bits & ((1ULL << 52) - 1);
    ZcDfVal r;
    if (be == 0x7FF) {
        r.sign = sign; r.exp = 0; r.coef = 0; r.snan = 0;
        r.cls = frac ? ZC_DF_NAN : ZC_DF_INF;
        return r;
    }
    uint64_t m;
    int e;
    if (be == 0) { m = frac; e = -1074; }
    else { m = frac | (1ULL << 52); e = be - 1075; }
    if (m == 0) {
        r.sign = sign; r.cls = ZC_DF_FIN; r.snan = 0; r.coef = 0; r.exp = 0;
        return r;
    }
    return zc_df_from_binary(f, sign, m, e);
}
static ZcDfVal zc_df_from_float_bits(const ZcDfFmt *f, float x) {
    uint32_t bits;
    memcpy(&bits, &x, 4);
    int sign = (int)(bits >> 31);
    int be = (int)((bits >> 23) & 0xFF);
    uint32_t frac = bits & ((1u << 23) - 1);
    ZcDfVal r;
    if (be == 0xFF) {
        r.sign = sign; r.exp = 0; r.coef = 0; r.snan = 0;
        r.cls = frac ? ZC_DF_NAN : ZC_DF_INF;
        return r;
    }
    uint64_t m;
    int e;
    if (be == 0) { m = frac; e = -149; }
    else { m = frac | (1u << 23); e = be - 150; }
    if (m == 0) {
        r.sign = sign; r.cls = ZC_DF_FIN; r.snan = 0; r.coef = 0; r.exp = 0;
        return r;
    }
    return zc_df_from_binary(f, sign, m, e);
}

/* binary128 -> decimal (for __float128 literals appearing in
 * decimal constant expressions): the exact value rounded once
 * through zc_df_pack_bn, with the bignum capped like
 * zc_df_from_binary. */
static ZcDfVal zc_df_from_binary128(const ZcDfFmt *f, uint64_t lo, uint64_t hi) {
    int sign = (int)(hi >> 63);
    int be = (int)((hi >> 48) & 0x7FFF);
    unsigned __int128 frac = ((unsigned __int128)(hi & 0x0000FFFFFFFFFFFFULL) << 64) | lo;
    ZcDfVal r;
    if (be == 0x7FFF) {
        r.sign = sign; r.exp = 0; r.coef = 0; r.snan = 0;
        r.cls = frac ? ZC_DF_NAN : ZC_DF_INF;
        return r;
    }
    unsigned __int128 m;
    int e;
    if (be == 0) { m = frac; e = -16494; }
    else { m = frac | ((unsigned __int128)1 << 112); e = be - 16383 - 112; }
    if (m == 0) {
        r.sign = sign; r.cls = ZC_DF_FIN; r.snan = 0; r.coef = 0; r.exp = 0;
        return r;
    }
    ZcDfBn b;
    zc_df_bn_from_u128(&b, m);
    int dropped = 0, sticky = 0, exp10;
    if (e >= 0) {
        for (int i = 0; i < e; i++) zc_df_bn_mul_small_cap(&b, 2, &dropped, &sticky);
        exp10 = dropped;
    } else {
        for (int i = 0; i < -e; i++) zc_df_bn_mul_small_cap(&b, 5, &dropped, &sticky);
        exp10 = e + dropped;
    }
    return zc_df_pack_bn(f, sign, &b, exp10, sticky, exp10);
}

/* Correctly-rounded decimal -> double/float through the exact
 * decimal expansion and the host's strtod/strtof (both correctly
 * rounded for arbitrary-length input). */
static double zc_df_to_double(ZcDfVal v) {
    if (v.cls == ZC_DF_NAN) { uint64_t u = 0x7FF8000000000000ULL | ((uint64_t)v.sign << 63); double d; memcpy(&d, &u, 8); return d; }
    if (v.cls == ZC_DF_INF) { uint64_t u = 0x7FF0000000000000ULL | ((uint64_t)v.sign << 63); double d; memcpy(&d, &u, 8); return d; }
    if (v.coef == 0) return v.sign ? -0.0 : 0.0;
    char buf[64];
    unsigned __int128 cf = v.coef;
    char dig[40];
    int nd = 0;
    while (cf) { dig[nd++] = (char)('0' + (int)(cf % 10)); cf /= 10; }
    int w = 0;
    if (v.sign) buf[w++] = '-';
    for (int i = nd - 1; i >= 0; i--) buf[w++] = dig[i];
    buf[w++] = 'e';
    int ex = v.exp;
    char eb[16];
    int en = 0;
    if (ex < 0) { buf[w++] = '-'; ex = -ex; }
    if (ex == 0) eb[en++] = '0';
    while (ex) { eb[en++] = (char)('0' + ex % 10); ex /= 10; }
    for (int i = en - 1; i >= 0; i--) buf[w++] = eb[i];
    buf[w] = 0;
    return strtod(buf, NULL);
}
static float zc_df_to_float(ZcDfVal v) {
    if (v.cls == ZC_DF_NAN) { uint32_t u = 0x7FC00000u | ((uint32_t)v.sign << 31); float f; memcpy(&f, &u, 4); return f; }
    if (v.cls == ZC_DF_INF) { uint32_t u = 0x7F800000u | ((uint32_t)v.sign << 31); float f; memcpy(&f, &u, 4); return f; }
    if (v.coef == 0) return v.sign ? -0.0f : 0.0f;
    char buf[64];
    unsigned __int128 cf = v.coef;
    char dig[40];
    int nd = 0;
    while (cf) { dig[nd++] = (char)('0' + (int)(cf % 10)); cf /= 10; }
    int w = 0;
    if (v.sign) buf[w++] = '-';
    for (int i = nd - 1; i >= 0; i--) buf[w++] = dig[i];
    buf[w++] = 'e';
    int ex = v.exp;
    char eb[16];
    int en = 0;
    if (ex < 0) { buf[w++] = '-'; ex = -ex; }
    if (ex == 0) eb[en++] = '0';
    while (ex) { eb[en++] = (char)('0' + ex % 10); ex /= 10; }
    for (int i = en - 1; i >= 0; i--) buf[w++] = eb[i];
    buf[w] = 0;
    return strtof(buf, NULL);
}

#endif /* ZERO_CC_PARSER_DEC_FOLD_H */
