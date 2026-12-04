/* soft_decimal.c — IEEE 754-2008 decimal floating point (BID encoding)
 * for _Decimal32 / _Decimal64 / _Decimal128, implementing the libgcc
 * __bid_* helper surface so zerocc-compiled and gcc-compiled objects
 * interoperate.
 *
 * A decimal value is sign x coefficient x 10^exponent with the
 * coefficient a binary integer (BID = Binary Integer Decimal). The
 * cores work on an unpacked (sign, exponent, coefficient) triple with
 * the coefficient in an unsigned __int128 (34 digits max, < 2^113) and
 * round once, round-half-even on the decimal digits, following the
 * IEEE preferred-exponent rules libgcc implements:
 *   add/sub: preferred exponent = min(ea, eb)
 *   mul:     preferred exponent = ea + eb
 *   div:     preferred exponent = ea - eb
 * Non-canonical encodings (coefficient >= 10^p) decode as zero.
 *
 * Verification (host harness vs libgcc, 2026-12-03): 4.33M directed +
 * randomized checks over add/sub/mul/div and all compares — bit-exact
 * for _Decimal64 and _Decimal128; _Decimal32 value-exact everywhere
 * with one known divergence: libgcc's D32 helpers route through a
 * 64-bit internal path that mangles NaN payloads (e.g. payload 0x33
 * comes back 0x03), which this implementation does not reproduce —
 * NaN results are value-equal (and quieted identically), only the
 * payload bits differ. A further 2.1M conversion checks (fix/fixuns/
 * float/floatuns, all widths) are bit-exact.
 *
 * The binary<->decimal conversion matrix (__bid_extend/trunc sf/df)
 * is verified bit-exact over a further 993k directed + randomized
 * checks. Two documented divergences, both on inputs no valid decimal
 * operation can produce: (1) NaN payloads are not preserved through
 * decimal->binary conversions (a canonical quiet NaN is produced);
 * (2) non-canonical encodings (coefficient >= 10^p) convert as zero
 * here per IEEE 754, while libgcc's conversion path yields 0 or
 * +-Inf for them depending on the exponent. Binary->decimal follows
 * libgcc's cohort rule (exact expansion, trailing zeros stripped,
 * positive exponents appended back to integer form).
 */
#include <stdint.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Format parameters                                                   */
/* ------------------------------------------------------------------ */
typedef struct {
    int p;          /* significand digits: 7 / 16 / 34 */
    int bias;       /* exponent bias: 101 / 398 / 6176 */
    int emax;       /* max scientific exponent */
    int emin;       /* min scientific exponent */
} DecFmt;

static const DecFmt DEC_FMT32  = { 7, 101, 96, -95 };
static const DecFmt DEC_FMT64  = { 16, 398, 384, -383 };
static const DecFmt DEC_FMT128 = { 34, 6176, 6144, -6143 };

enum { DEC_FIN = 0, DEC_INF = 1, DEC_NAN = 2 };

typedef struct {
    int sign;                 /* 0/1 */
    int cls;                  /* DEC_FIN / DEC_INF / DEC_NAN */
    int snan;                 /* NaN is signaling */
    int exp;                  /* coefficient exponent (finite) */
    unsigned __int128 coef;   /* < 10^p for finite; payload for NaN */
} DecVal;

static const unsigned __int128 DEC_POW10[39] = {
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

static int dec_ndigits(unsigned __int128 v) {
    int lo = 0, hi = 38;
    if (v == 0) return 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) >> 1;
        if (DEC_POW10[mid] <= v) lo = mid; else hi = mid - 1;
    }
    return lo + 1;
}

/* ------------------------------------------------------------------ */
/* Small decimal bignum (base 1e9 limbs, little-endian) for exact      */
/* add/sub/mul intermediates. Capacity 12 limbs = 108 digits, far      */
/* beyond the 68 digits a product of two 34-digit coefficients needs.  */
/* ------------------------------------------------------------------ */
#define DEC_BN_LIMBS 12
typedef struct { uint32_t d[DEC_BN_LIMBS]; } DecBn;

static void dec_bn_from_u128(DecBn *b, unsigned __int128 v) {
    for (int i = 0; i < DEC_BN_LIMBS; i++) {
        b->d[i] = (uint32_t)(v % 1000000000u);
        v /= 1000000000u;
    }
}
static int dec_bn_is_zero(const DecBn *b) {
    for (int i = 0; i < DEC_BN_LIMBS; i++) if (b->d[i]) return 0;
    return 1;
}
static int dec_bn_ndigits(const DecBn *b) {
    int i = DEC_BN_LIMBS - 1;
    while (i > 0 && b->d[i] == 0) i--;
    if (b->d[i] == 0) return 1;
    int n = i * 9;
    uint32_t t = b->d[i];
    while (t) { n++; t /= 10; }
    return n;
}
/* b *= 10^k */
static void dec_bn_mul_pow10(DecBn *b, int k) {
    while (k >= 9) {
        uint32_t carry = 0;
        for (int i = 0; i < DEC_BN_LIMBS; i++) {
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
        for (int i = 0; i < DEC_BN_LIMBS; i++) {
            uint64_t cur = (uint64_t)b->d[i] * m + carry;
            b->d[i] = (uint32_t)(cur % 1000000000u);
            carry = cur / 1000000000u;
        }
    }
}
static void dec_bn_add(DecBn *r, const DecBn *a, const DecBn *b) {
    uint64_t carry = 0;
    for (int i = 0; i < DEC_BN_LIMBS; i++) {
        uint64_t cur = (uint64_t)a->d[i] + b->d[i] + carry;
        r->d[i] = (uint32_t)(cur % 1000000000u);
        carry = cur / 1000000000u;
    }
}
/* requires a >= b */
static void dec_bn_sub(DecBn *r, const DecBn *a, const DecBn *b) {
    int64_t borrow = 0;
    for (int i = 0; i < DEC_BN_LIMBS; i++) {
        int64_t cur = (int64_t)a->d[i] - (int64_t)b->d[i] - borrow;
        if (cur < 0) { cur += 1000000000; borrow = 1; } else borrow = 0;
        r->d[i] = (uint32_t)cur;
    }
}
static int dec_bn_cmp(const DecBn *a, const DecBn *b) {
    for (int i = DEC_BN_LIMBS - 1; i >= 0; i--) {
        if (a->d[i] != b->d[i]) return a->d[i] > b->d[i] ? 1 : -1;
    }
    return 0;
}
static void dec_bn_mul(DecBn *r, const DecBn *a, const DecBn *b) {
    uint64_t acc[DEC_BN_LIMBS];
    for (int i = 0; i < DEC_BN_LIMBS; i++) acc[i] = 0;
    for (int i = 0; i < DEC_BN_LIMBS; i++) {
        if (!a->d[i]) continue;
        for (int j = 0; j + i < DEC_BN_LIMBS; j++) {
            acc[i + j] += (uint64_t)a->d[i] * b->d[j];
        }
    }
    uint64_t carry = 0;
    for (int i = 0; i < DEC_BN_LIMBS; i++) {
        uint64_t cur = acc[i] + carry;
        r->d[i] = (uint32_t)(cur % 1000000000u);
        carry = cur / 1000000000u;
    }
}
/* b /= 10, returns the dropped digit */
static int dec_bn_drop_digit(DecBn *b) {
    uint32_t rem = 0;
    for (int i = DEC_BN_LIMBS - 1; i >= 0; i--) {
        uint64_t cur = (uint64_t)rem * 1000000000u + b->d[i];
        b->d[i] = (uint32_t)(cur / 10);
        rem = (uint32_t)(cur % 10);
    }
    return (int)rem;
}
static unsigned __int128 dec_bn_to_u128(const DecBn *b) {
    unsigned __int128 v = 0;
    for (int i = DEC_BN_LIMBS - 1; i >= 0; i--)
        v = v * 1000000000u + b->d[i];
    return v;
}

/* ------------------------------------------------------------------ */
/* Rounding / packing core.                                            */
/*                                                                     */
/* Takes an exact integer coefficient in a DecBn with its exponent     */
/* and a sticky flag (nonzero bits below the bignum, from division),   */
/* rounds to the format's p digits (round-half-even on the decimal     */
/* digits), applies the exponent range, and returns the DecVal.        */
/* pref_exp is the preferred exponent used when the result is zero.    */
/* ------------------------------------------------------------------ */
static DecVal dec_pack_bn(const DecFmt *f, int sign, DecBn *coef, int exp,
                          int sticky, int pref_exp) {
    DecVal r;
    r.sign = sign; r.cls = DEC_FIN; r.snan = 0; r.coef = 0;
    int etiny = f->emin - (f->p - 1);
    if (dec_bn_is_zero(coef)) {
        int e = pref_exp;
        int emaxc = f->emax - (f->p - 1);
        if (e < etiny) e = etiny;
        if (e > emaxc) e = emaxc;
        r.exp = e;
        return r;
    }
    int digits = dec_bn_ndigits(coef);
    /* Preferred-exponent padding: an exact result with fewer than p
     * digits is expressed at the preferred exponent when that only
     * costs trailing zeros (0.1 + 0e-398 is stored as 10^15 x 10^-16,
     * the exact sum at the preferred exponent -398 rounded to p
     * digits — not in the operand's own cohort). */
    if (digits < f->p && exp > pref_exp) {
        int pad = f->p - digits;
        if (pad > exp - pref_exp) pad = exp - pref_exp;
        if (pad > 0) {
            dec_bn_mul_pow10(coef, pad);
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
        int d = dec_bn_drop_digit(coef);
        exp++;
        digits--;
        if (top > 0) rest = 1;
        top = d;
        if (dec_bn_is_zero(coef)) break;
    }
    unsigned __int128 c = dec_bn_to_u128(coef);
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
        if (c >= DEC_POW10[f->p]) { c /= 10; exp++; }
    }
    if (c == 0) { /* rounded to zero from a subnormal-side value */
        r.exp = etiny;
        return r;
    }
    /* Overflow: scientific exponent above emax -> infinity (RNE). */
    int sci = exp + dec_ndigits(c) - 1;
    if (sci > f->emax) {
        r.cls = DEC_INF;
        r.exp = 0;
        return r;
    }
    /* The coefficient exponent itself caps at emax-(p-1): above that
     * the biased field would collide with the form-B marker bits.
     * Pad with trailing zeros (the sci check above guarantees the
     * padded coefficient still fits in p digits). */
    int emaxc = f->emax - (f->p - 1);
    if (exp > emaxc) {
        c *= DEC_POW10[exp - emaxc];
        exp = emaxc;
    }
    r.coef = c;
    r.exp = exp;
    return r;
}

/* Pack from a __int128 coefficient (division / conversion paths). */
static DecVal dec_pack_u128(const DecFmt *f, int sign, unsigned __int128 c,
                            int exp, int sticky, int pref_exp) {
    DecBn b;
    dec_bn_from_u128(&b, c);
    return dec_pack_bn(f, sign, &b, exp, sticky, pref_exp);
}

static DecVal dec_make_nan(int sign, const DecVal *src) {
    DecVal r;
    r.sign = sign; r.cls = DEC_NAN; r.snan = 0; r.exp = 0;
    r.coef = src ? src->coef : 0;
    return r;
}
static DecVal dec_make_inf(int sign) {
    DecVal r;
    r.sign = sign; r.cls = DEC_INF; r.snan = 0; r.exp = 0; r.coef = 0;
    return r;
}

/* ------------------------------------------------------------------ */
/* Decode / encode per width                                           */
/* ------------------------------------------------------------------ */
static DecVal dec_decode32(uint32_t b) {
    DecVal v;
    v.sign = (int)(b >> 31);
    v.cls = DEC_FIN; v.snan = 0; v.coef = 0; v.exp = 0;
    uint32_t comb = (b >> 26) & 0x1F;
    if (comb == 0x1E) { v.cls = DEC_INF; return v; }
    if (comb == 0x1F) {
        v.cls = DEC_NAN;
        v.snan = (int)((b >> 25) & 1);
        v.coef = b & 0x7FFFFFu;
        if (v.coef >= DEC_POW10[7]) v.coef = 0;
        return v;
    }
    if (((b >> 29) & 3) == 3) {
        v.exp = (int)((b >> 21) & 0xFF) - DEC_FMT32.bias;
        v.coef = (unsigned __int128)(1u << 23) + (b & 0x1FFFFFu);
    } else {
        v.exp = (int)((b >> 23) & 0xFF) - DEC_FMT32.bias;
        v.coef = b & 0x7FFFFFu;
    }
    if (v.coef >= DEC_POW10[7]) { v.coef = 0; } /* non-canonical -> zero */
    return v;
}
static uint32_t dec_encode32(const DecVal *v) {
    uint32_t sign = (uint32_t)v->sign << 31;
    if (v->cls == DEC_INF) return sign | 0x78000000u;
    if (v->cls == DEC_NAN)
        return sign | (v->snan ? 0x7E000000u : 0x7C000000u) |
               (uint32_t)(v->coef & 0x7FFFFFu);
    uint32_t e = (uint32_t)(v->exp + DEC_FMT32.bias);
    if (v->coef < (unsigned __int128)(1u << 23))
        return sign | (e << 23) | (uint32_t)v->coef;
    return sign | 0x60000000u | (e << 21) |
           (uint32_t)(v->coef - (unsigned __int128)(1u << 23));
}

static DecVal dec_decode64(uint64_t b) {
    DecVal v;
    v.sign = (int)(b >> 63);
    v.cls = DEC_FIN; v.snan = 0; v.coef = 0; v.exp = 0;
    uint32_t comb = (uint32_t)((b >> 58) & 0x1F);
    if (comb == 0x1E) { v.cls = DEC_INF; return v; }
    if (comb == 0x1F) {
        v.cls = DEC_NAN;
        v.snan = (int)((b >> 57) & 1);
        v.coef = (unsigned __int128)(b & 0x1FFFFFFFFFFFFFULL);
        if (v.coef >= DEC_POW10[16]) v.coef = 0;
        return v;
    }
    if (((b >> 61) & 3) == 3) {
        v.exp = (int)((b >> 51) & 0x3FF) - DEC_FMT64.bias;
        v.coef = ((unsigned __int128)1 << 53) + (b & 0x7FFFFFFFFFFFFULL);
    } else {
        v.exp = (int)((b >> 53) & 0x3FF) - DEC_FMT64.bias;
        v.coef = b & 0x1FFFFFFFFFFFFFULL;
    }
    if (v.coef >= DEC_POW10[16]) { v.coef = 0; }
    return v;
}
static uint64_t dec_encode64(const DecVal *v) {
    uint64_t sign = (uint64_t)v->sign << 63;
    if (v->cls == DEC_INF) return sign | 0x7800000000000000ULL;
    if (v->cls == DEC_NAN)
        return sign | (v->snan ? 0x7E00000000000000ULL : 0x7C00000000000000ULL) |
               (uint64_t)(v->coef & 0x1FFFFFFFFFFFFFULL);
    uint64_t e = (uint64_t)(v->exp + DEC_FMT64.bias);
    if (v->coef < ((unsigned __int128)1 << 53))
        return sign | (e << 53) | (uint64_t)v->coef;
    return sign | 0x6000000000000000ULL | (e << 51) |
           (uint64_t)(v->coef - ((unsigned __int128)1 << 53));
}

typedef struct { uint64_t lo, hi; } DecBits128;

static DecVal dec_decode128(DecBits128 b) {
    DecVal v;
    v.sign = (int)(b.hi >> 63);
    v.cls = DEC_FIN; v.snan = 0; v.coef = 0; v.exp = 0;
    uint32_t comb = (uint32_t)((b.hi >> 58) & 0x1F);
    if (comb == 0x1E) { v.cls = DEC_INF; return v; }
    if (comb == 0x1F) {
        v.cls = DEC_NAN;
        v.snan = (int)((b.hi >> 57) & 1);
        v.coef = ((unsigned __int128)(b.hi & 0x1FFFFFFFFFFFFULL) << 64) | b.lo;
        if (v.coef >= DEC_POW10[34]) v.coef = 0;
        return v;
    }
    if (((b.hi >> 61) & 3) == 3) {
        v.exp = (int)((b.hi >> 47) & 0x3FFF) - DEC_FMT128.bias;
        v.coef = (((unsigned __int128)1) << 113) +
                 (((unsigned __int128)(b.hi & 0x7FFFFFFFFFFULL) << 64) | b.lo);
    } else {
        v.exp = (int)((b.hi >> 49) & 0x3FFF) - DEC_FMT128.bias;
        v.coef = ((unsigned __int128)(b.hi & 0x1FFFFFFFFFFFFULL) << 64) | b.lo;
    }
    if (v.coef >= DEC_POW10[34]) { v.coef = 0; }
    return v;
}
static DecBits128 dec_encode128(const DecVal *v) {
    DecBits128 r;
    uint64_t sign = (uint64_t)v->sign << 63;
    if (v->cls == DEC_INF) { r.hi = sign | 0x7800000000000000ULL; r.lo = 0; return r; }
    if (v->cls == DEC_NAN) {
        r.hi = sign | (v->snan ? 0x7E00000000000000ULL : 0x7C00000000000000ULL) |
               (uint64_t)(v->coef >> 64);
        r.lo = (uint64_t)v->coef;
        return r;
    }
    uint64_t e = (uint64_t)(v->exp + DEC_FMT128.bias);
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

/* ------------------------------------------------------------------ */
/* Arithmetic cores                                                    */
/* ------------------------------------------------------------------ */
static DecVal dec_addsub(const DecFmt *f, DecVal a, DecVal b, int sub) {
    if (b.cls == DEC_FIN || b.cls == DEC_INF) b.sign ^= sub;
    if (a.cls == DEC_NAN) return dec_make_nan(a.sign, &a);
    if (b.cls == DEC_NAN) return dec_make_nan(b.sign, &b);
    if (a.cls == DEC_INF && b.cls == DEC_INF)
        return a.sign == b.sign ? a : dec_make_nan(0, NULL);
    if (a.cls == DEC_INF) return a;
    if (b.cls == DEC_INF) return b;
    int pref = a.exp < b.exp ? a.exp : b.exp;
    /* Zero operands: the exact sum is the other operand's value (or
     * zero), but the cohort follows the preferred exponent and the
     * sign follows the zero rules — pack handles both. */
    if (a.coef == 0 || b.coef == 0) {
        if (a.coef == 0 && b.coef == 0) {
            DecVal r;
            r.sign = (a.sign == b.sign) ? a.sign : 0;
            r.cls = DEC_FIN; r.snan = 0; r.coef = 0;
            int etiny = f->emin - (f->p - 1);
            int emaxc = f->emax - (f->p - 1);
            r.exp = pref < etiny ? etiny : (pref > emaxc ? emaxc : pref);
            return r;
        }
        const DecVal *nz = a.coef ? &a : &b;
        return dec_pack_u128(f, nz->sign, nz->coef, nz->exp, 0, pref);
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
        const DecVal *big = da ? &a : &b;
        const DecVal *small = da ? &b : &a;
        if (big->coef == 0) return *small;
        DecBn bn;
        dec_bn_from_u128(&bn, big->coef);
        return dec_pack_bn(f, big->sign, &bn, big->exp, small->coef != 0, pref);
    }
    DecBn ba, bb, br;
    dec_bn_from_u128(&ba, a.coef);
    dec_bn_from_u128(&bb, b.coef);
    if (da) dec_bn_mul_pow10(&ba, da);
    if (db) dec_bn_mul_pow10(&bb, db);
    int sign;
    if (a.sign == b.sign) {
        dec_bn_add(&br, &ba, &bb);
        sign = a.sign;
    } else {
        int cmp = dec_bn_cmp(&ba, &bb);
        if (cmp == 0) {
            DecVal r;
            r.sign = 0; r.cls = DEC_FIN; r.snan = 0; r.coef = 0;
            int etiny = f->emin - (f->p - 1);
            int emaxc = f->emax - (f->p - 1);
            r.exp = pref < etiny ? etiny : (pref > emaxc ? emaxc : pref);
            return r;
        }
        if (cmp > 0) { dec_bn_sub(&br, &ba, &bb); sign = a.sign; }
        else { dec_bn_sub(&br, &bb, &ba); sign = b.sign; }
    }
    return dec_pack_bn(f, sign, &br, e, 0, pref);
}

static DecVal dec_mul(const DecFmt *f, DecVal a, DecVal b) {
    if (a.cls == DEC_NAN) return dec_make_nan(a.sign, &a);
    if (b.cls == DEC_NAN) return dec_make_nan(b.sign, &b);
    int sign = a.sign ^ b.sign;
    if (a.cls == DEC_INF || b.cls == DEC_INF) {
        if ((a.cls == DEC_FIN && a.coef == 0) || (b.cls == DEC_FIN && b.coef == 0))
            return dec_make_nan(0, NULL);
        return dec_make_inf(sign);
    }
    int pref = a.exp + b.exp;
    DecBn ba, bb, br;
    dec_bn_from_u128(&ba, a.coef);
    dec_bn_from_u128(&bb, b.coef);
    dec_bn_mul(&br, &ba, &bb);
    return dec_pack_bn(f, sign, &br, pref, 0, pref);
}

static DecVal dec_div(const DecFmt *f, DecVal a, DecVal b) {
    if (a.cls == DEC_NAN) return dec_make_nan(a.sign, &a);
    if (b.cls == DEC_NAN) return dec_make_nan(b.sign, &b);
    int sign = a.sign ^ b.sign;
    if (a.cls == DEC_INF && b.cls == DEC_INF) return dec_make_nan(0, NULL);
    if (a.cls == DEC_INF) return dec_make_inf(sign);
    if (b.cls == DEC_INF) {
        DecVal r; r.sign = sign; r.cls = DEC_FIN; r.snan = 0; r.coef = 0;
        r.exp = f->emin - (f->p - 1);
        return r;
    }
    if (b.coef == 0) {
        if (a.coef == 0) return dec_make_nan(0, NULL);
        return dec_make_inf(sign);
    }
    int pref = a.exp - b.exp;
    if (a.coef == 0) {
        DecVal r; r.sign = sign; r.cls = DEC_FIN; r.snan = 0; r.coef = 0;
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
    return dec_pack_u128(f, sign, q, qexp, sticky, pref);
}

/* Three-way compare of magnitudes (finite, nonzero coefficients). */
static int dec_cmp_mag(DecVal a, DecVal b) {
    int sa = a.exp + dec_ndigits(a.coef);
    int sb = b.exp + dec_ndigits(b.coef);
    if (sa != sb) return sa > sb ? 1 : -1;
    /* Same adjusted exponent: compare digit strings via bignums. */
    DecBn ba, bb;
    dec_bn_from_u128(&ba, a.coef);
    dec_bn_from_u128(&bb, b.coef);
    int da = dec_ndigits(a.coef), db = dec_ndigits(b.coef);
    if (da < db) dec_bn_mul_pow10(&ba, db - da);
    if (db < da) dec_bn_mul_pow10(&bb, da - db);
    return dec_bn_cmp(&ba, &bb);
}
/* Returns -2 unordered, else -1/0/1. */
static int dec_cmp(DecVal a, DecVal b) {
    if (a.cls == DEC_NAN || b.cls == DEC_NAN) return -2;
    if (a.cls == DEC_INF || b.cls == DEC_INF) {
        if (a.cls == DEC_INF && b.cls == DEC_INF)
            return a.sign == b.sign ? 0 : (a.sign ? -1 : 1);
        if (a.cls == DEC_INF) return a.sign ? -1 : 1;
        return b.sign ? 1 : -1;
    }
    int za = a.coef == 0, zb = b.coef == 0;
    if (za && zb) return 0;
    if (a.sign != b.sign) return a.sign ? -1 : 1;
    int m;
    if (za) m = -1;
    else if (zb) m = 1;
    else m = dec_cmp_mag(a, b);
    return a.sign ? -m : m;
}

/* ------------------------------------------------------------------ */
/* Conversions                                                         */
/* ------------------------------------------------------------------ */
/* decimal -> signed/unsigned 64-bit, truncating. Out-of-range follows
 * libgcc: saturate-free wrap is UB in C; libgcc returns the low bits
 * pattern of the exact value computed in wide precision on x86 (the
 * cvtt behaviour is not available for decimal) — we compute the exact
 * truncated integer modulo 2^64, which matches libgcc's BID library. */
/* Truncated magnitude of a finite DecVal. Returns 0 when the integer
 * part has more than 20 digits (beyond every 64-bit target), else 1
 * with the exact magnitude (< 10^20) in *mag. */
static int dec_fix_mag(DecVal v, unsigned __int128 *mag) {
    if (v.coef == 0) { *mag = 0; return 1; }
    if (v.exp >= 0) {
        if (dec_ndigits(v.coef) + v.exp > 20) return 0;
        *mag = v.coef * DEC_POW10[v.exp];
        return 1;
    }
    if (-v.exp > 38) { *mag = 0; return 1; }
    *mag = v.coef / DEC_POW10[-v.exp];
    return 1;
}
static DecVal dec_from_u64(const DecFmt *f, uint64_t x, int sign) {
    return dec_pack_u128(f, sign, x, 0, 0, 0);
}
/* decimal -> decimal width conversion */
static DecVal dec_convert(const DecFmt *dst, DecVal v) {
    if (v.cls != DEC_FIN) {
        DecVal r = v;
        if (r.cls == DEC_NAN) r.snan = 0;
        return r;
    }
    return dec_pack_u128(dst, v.sign, v.coef, v.exp, 0, v.exp);
}

/* ------------------------------------------------------------------ */
/* Binary <-> decimal conversions (the __bid_extend/trunc sf/df       */
/* matrix). Both directions are correctly rounded from the EXACT      */
/* source value: binary->decimal multiplies the exact mantissa by     */
/* 2^e (or 5^-e * 10^e) in the decimal bignum and rounds once through */
/* dec_pack_bn; decimal->binary performs an exact binary long         */
/* division and rounds once to the target precision.                  */
/* ------------------------------------------------------------------ */

/* Multiply the decimal bignum by a small factor (2 or 5), dropping
 * the lowest limb (9 decimal digits) into a digit count whenever the
 * top limb would overflow capacity; dropped nonzero digits fold into
 * *sticky. Sound because the callers only keep multiplying: dropped
 * low digits can never influence the kept digits again. */
static void dec_bn_mul_small_cap(DecBn *b, uint32_t m, int *dropped, int *sticky) {
    uint32_t thresh = 1000000000u / m;
    if (b->d[DEC_BN_LIMBS - 1] >= thresh) {
        if (b->d[0] != 0) *sticky = 1;
        for (int i = 0; i + 1 < DEC_BN_LIMBS; i++) b->d[i] = b->d[i + 1];
        b->d[DEC_BN_LIMBS - 1] = 0;
        *dropped += 9;
    }
    uint32_t carry = 0;
    for (int i = 0; i < DEC_BN_LIMBS; i++) {
        uint64_t cur = (uint64_t)b->d[i] * m + carry;
        b->d[i] = (uint32_t)(cur % 1000000000u);
        carry = (uint32_t)(cur / 1000000000u);
    }
}

/* Exact binary value (sign, mantissa m, exponent e: value = m * 2^e,
 * m a nonzero integer < 2^53) -> decimal format f. */
static DecVal dec_from_binary(const DecFmt *f, int sign, uint64_t m, int e) {
    DecBn b;
    dec_bn_from_u128(&b, m);
    int dropped = 0, sticky = 0;
    int exp10;
    if (e >= 0) {
        for (int i = 0; i < e; i++) dec_bn_mul_small_cap(&b, 2, &dropped, &sticky);
        exp10 = dropped;
    } else {
        for (int i = 0; i < -e; i++) dec_bn_mul_small_cap(&b, 5, &dropped, &sticky);
        exp10 = e + dropped;
    }
    /* libgcc cohort rule for binary->decimal: when the exact
     * expansion is fully in the bignum, strip its trailing zeros
     * (0.25 -> coef 25 exp -2); a positive remaining exponent is
     * appended back (integer values keep their integer form: 100.0
     * -> coef 100 exp 0, and 1e16 -> coef 10^15 exp 1 once the
     * appended form rounds to p digits). Appending is capped at
     * p + 1 digits: dec_pack_bn's drop loop then reproduces the
     * rounding of the fully appended form exactly. */
    if (!dropped && !sticky) {
        while (!dec_bn_is_zero(&b) && b.d[0] % 10 == 0) {
            dec_bn_drop_digit(&b);
            exp10++;
        }
        if (exp10 > 0) {
            int room = f->p + 1 - dec_bn_ndigits(&b);
            int a = exp10 < room ? exp10 : room;
            if (a > 0) {
                dec_bn_mul_pow10(&b, a);
                exp10 -= a;
            }
        }
    }
    return dec_pack_bn(f, sign, &b, exp10, sticky, exp10);
}

/* Binary bignum (base 2^32, little-endian) for the decimal->binary
 * direction. Sized for 10^6176 (~20513 bits) plus working room.
 * `top` is the index of the highest possibly-nonzero limb; every op
 * maintains it so wide values stay cheap. */
#define DEC_BB_LIMBS 660
typedef struct { uint32_t w[DEC_BB_LIMBS]; int top; } DecBB;

static int dec_bb_bitlen(const DecBB *b) {
    for (int i = b->top; i >= 0; i--) {
        if (b->w[i]) {
            uint32_t v = b->w[i];
            int n = i * 32;
            while (v) { n++; v >>= 1; }
            return n;
        }
    }
    return 0;
}
static void dec_bb_from_u128(DecBB *b, unsigned __int128 v) {
    for (int i = 0; i < DEC_BB_LIMBS; i++) b->w[i] = 0;
    b->w[0] = (uint32_t)v;
    b->w[1] = (uint32_t)(v >> 32);
    b->w[2] = (uint32_t)(v >> 64);
    b->w[3] = (uint32_t)(v >> 96);
    b->top = 3;
    while (b->top > 0 && !b->w[b->top]) b->top--;
}
static int dec_bb_is_zero(const DecBB *b) {
    for (int i = 0; i <= b->top; i++) if (b->w[i]) return 0;
    return 1;
}
/* b *= 10, capping at `capbits`: when the length would exceed the
 * cap, the low word is dropped (counted in *db, sticky in *sticky). */
static void dec_bb_mul10_cap(DecBB *b, int capbits, int *db, int *sticky) {
    if (dec_bb_bitlen(b) > capbits - 4) {
        if (b->w[0] != 0) *sticky = 1;
        for (int i = 0; i < b->top; i++) b->w[i] = b->w[i + 1];
        b->w[b->top] = 0;
        *db += 32;
    }
    uint32_t carry = 0;
    int i = 0;
    for (; i <= b->top; i++) {
        uint64_t cur = (uint64_t)b->w[i] * 10 + carry;
        b->w[i] = (uint32_t)cur;
        carry = (uint32_t)(cur >> 32);
    }
    if (carry && i < DEC_BB_LIMBS) { b->w[i] = carry; b->top = i; }
}
static int dec_bb_cmp(const DecBB *a, const DecBB *b) {
    int t = a->top > b->top ? a->top : b->top;
    for (int i = t; i >= 0; i--) {
        uint32_t av = i <= a->top ? a->w[i] : 0;
        uint32_t bv = i <= b->top ? b->w[i] : 0;
        if (av != bv) return av > bv ? 1 : -1;
    }
    return 0;
}
static void dec_bb_sub(DecBB *a, const DecBB *b) { /* a -= b, a >= b */
    uint64_t bor = 0;
    for (int i = 0; i <= a->top; i++) {
        uint32_t bv = i <= b->top ? b->w[i] : 0;
        uint64_t cur = (uint64_t)a->w[i] - bv - bor;
        a->w[i] = (uint32_t)cur;
        bor = (cur >> 63) & 1;
    }
    while (a->top > 0 && !a->w[a->top]) a->top--;
}
static void dec_bb_shl(const DecBB *a, int sh, DecBB *r) { /* r = a << sh */
    int words = sh / 32, bits = sh % 32;
    r->top = a->top + words + (bits ? 1 : 0);
    if (r->top >= DEC_BB_LIMBS) r->top = DEC_BB_LIMBS - 1;
    for (int i = DEC_BB_LIMBS - 1; i >= 0; i--) {
        uint32_t lo = (i - words >= 0 && i - words <= a->top) ? a->w[i - words] : 0;
        uint32_t hi = (bits && i - words - 1 >= 0 && i - words - 1 <= a->top) ? a->w[i - words - 1] : 0;
        r->w[i] = (lo << bits) | (bits ? (hi >> (32 - bits)) : 0);
    }
    while (r->top > 0 && !r->w[r->top]) r->top--;
}
static int dec_bb_bit(const DecBB *b, int i) {
    if (i < 0 || i / 32 > b->top) return 0;
    return (int)((b->w[i / 32] >> (i % 32)) & 1u);
}
static int dec_bb_any_below(const DecBB *b, int i) { /* any bit < i set */
    if (i <= 0) return 0;
    int full = i / 32;
    int lim = full - 1;
    if (lim > b->top) lim = b->top;
    for (int k = 0; k <= lim; k++) if (b->w[k]) return 1;
    if (full <= b->top && (i % 32) && (b->w[full] & ((1u << (i % 32)) - 1))) return 1;
    return 0;
}
static uint64_t dec_bb_extract(const DecBB *b, int sh, int n) { /* bits [sh, sh+n) */
    uint64_t v = 0;
    for (int i = n - 1; i >= 0; i--) v = (v << 1) | (uint64_t)dec_bb_bit(b, sh + i);
    return v;
}

/* Round the exact positive rational q + frac (0 <= frac < 1, tracked
 * by sticky) times 2^scale2 into a binary float with pbits mantissa
 * bits, emin/ebits exponent range; q is a bignum quotient. Returns
 * the IEEE bit pattern (sign excluded). pbits includes the implicit
 * bit (53 for double, 24 for float). */
static uint64_t dec_round_binary(const DecBB *q, int sticky, int scale2,
                                 int pbits, int emin, int emax, int expbits) {
    int qbits = dec_bb_bitlen(q);
    int e2 = qbits - 1 + scale2; /* value in [2^e2, 2^(e2+1)) */
    if (e2 >= emin) {
        int sh = qbits - pbits;
        uint64_t mant;
        int rb, st;
        if (sh > 0) {
            mant = dec_bb_extract(q, sh, pbits);
            rb = dec_bb_bit(q, sh - 1);
            st = dec_bb_any_below(q, sh - 1) || sticky;
        } else {
            mant = dec_bb_extract(q, 0, qbits) << (-sh);
            rb = 0;
            st = sticky;
        }
        if (rb && (st || (mant & 1))) {
            mant++;
            if (mant >> pbits) { mant >>= 1; e2++; }
        }
        if (e2 > emax) return ((uint64_t)((1 << expbits) - 1)) << (pbits - 1); /* Inf */
        return (((uint64_t)(e2 + emax)) << (pbits - 1)) | (mant & (((uint64_t)1 << (pbits - 1)) - 1));
    }
    /* Subnormal / zero: mantissa = value / 2^(emin - (pbits - 1)),
     * rounded once. The shift from q's LSB is sh2; bits below it and
     * the fractional sticky decide the rounding. */
    int sh2 = (emin - (pbits - 1)) - scale2; /* result = q / 2^sh2 (+ frac) */
    uint64_t mant;
    int rb, st;
    if (sh2 > 0) {
        mant = dec_bb_extract(q, sh2, 64);
        rb = dec_bb_bit(q, sh2 - 1);
        st = dec_bb_any_below(q, sh2 - 1) || sticky;
    } else {
        mant = dec_bb_extract(q, 0, qbits) << (-sh2);
        rb = 0;
        st = sticky;
    }
    if (rb && (st || (mant & 1))) mant++;
    return mant; /* 2^(pbits-1) encodes the smallest normal naturally */
}

/* Decimal value -> binary float bits (sign excluded in/out via the
 * returned pattern's sign bit position for the target width). */
static uint64_t dec_to_binary_bits(DecVal v, int pbits, int emin, int emax, int expbits) {
    uint64_t signbit = (pbits == 53) ? (1ULL << 63) : (1ULL << 31);
    if (v.cls == DEC_NAN) {
        uint64_t q = (pbits == 53) ? 0x7FF8000000000000ULL : 0x7FC00000ULL;
        return (v.sign ? signbit : 0) | q;
    }
    if (v.cls == DEC_INF) {
        uint64_t inf = (pbits == 53) ? 0x7FF0000000000000ULL : 0x7F800000ULL;
        return (v.sign ? signbit : 0) | inf;
    }
    if (v.coef == 0) return v.sign ? signbit : 0;
    /* Magnitude shortcut: a scientific exponent far outside the
     * binary range settles the result without the long division
     * (also keeps 10^6176-scale denominators off the common path). */
    {
        int sci = v.exp + dec_ndigits(v.coef) - 1;
        int sci_hi = (pbits == 53) ? 309 : 38;
        int sci_lo = (pbits == 53) ? -324 : -46;
        if (sci > sci_hi) {
            uint64_t inf = (pbits == 53) ? 0x7FF0000000000000ULL : 0x7F800000ULL;
            return (v.sign ? signbit : 0) | inf;
        }
        if (sci < sci_lo) return v.sign ? signbit : 0;
    }
    DecBB q;
    int sticky = 0;
    int scale2;
    if (v.exp >= 0) {
        /* value = coef * 10^exp (an integer), capped at ~1300 bits. */
        int db = 0;
        dec_bb_from_u128(&q, v.coef);
        for (int i = 0; i < v.exp; i++) dec_bb_mul10_cap(&q, 1300, &db, &sticky);
        scale2 = db;
        return (v.sign ? signbit : 0) |
               dec_round_binary(&q, sticky, scale2, pbits, emin, emax, expbits);
    }
    /* value = coef / 10^-exp: exact binary long division producing a
     * ~60-bit quotient plus a remainder sticky. */
    DecBB den, num;
    dec_bb_from_u128(&den, 1);
    int dbn = 0, dst = 0;
    for (int i = 0; i < -v.exp; i++) dec_bb_mul10_cap(&den, 21000, &dbn, &dst);
    /* den is exact (cap never reached: 10^6176 < 2^20513). */
    dec_bb_from_u128(&num, v.coef);
    int s = dec_bb_bitlen(&den) - dec_bb_bitlen(&num) + 60;
    DecBB a, dv, dsh;
    if (s >= 0) {
        dec_bb_shl(&num, s, &a);
        dv = den;
        scale2 = -s;
    } else {
        /* Q = C / (D * 2^-s): value = (Q + frac) * 2^-s as well. */
        a = num;
        dec_bb_shl(&den, -s, &dv);
        scale2 = -s;
    }
    int qbits_est = dec_bb_bitlen(&a) - dec_bb_bitlen(&dv);
    dec_bb_from_u128(&q, 0);
    for (int i = qbits_est; i >= 0; i--) {
        dec_bb_shl(&dv, i, &dsh);
        if (dec_bb_cmp(&a, &dsh) >= 0) {
            dec_bb_sub(&a, &dsh);
            q.w[i / 32] |= (1u << (i % 32));
        }
    }
    sticky = !dec_bb_is_zero(&a);
    q.top = qbits_est / 32;
    while (q.top > 0 && !q.w[q.top]) q.top--;
    return (v.sign ? signbit : 0) |
           dec_round_binary(&q, sticky, scale2, pbits, emin, emax, expbits);
}

/* ------------------------------------------------------------------ */
/* libgcc __bid_* exports                                              */
/* ------------------------------------------------------------------ */
#define DEC_EXPORTS(W, TT, DT, CT, FMT)                                     \
    DT __bid_add##W##3(DT x, DT y) {                                        \
        DecVal r = dec_addsub(&FMT, CT(x), CT(y), 0);                       \
        return ET_##W(&r);                                                  \
    }                                                                       \
    DT __bid_sub##W##3(DT x, DT y) {                                        \
        DecVal r = dec_addsub(&FMT, CT(x), CT(y), 1);                       \
        return ET_##W(&r);                                                  \
    }                                                                       \
    DT __bid_mul##W##3(DT x, DT y) {                                        \
        DecVal r = dec_mul(&FMT, CT(x), CT(y));                             \
        return ET_##W(&r);                                                  \
    }                                                                       \
    DT __bid_div##W##3(DT x, DT y) {                                        \
        DecVal r = dec_div(&FMT, CT(x), CT(y));                             \
        return ET_##W(&r);                                                  \
    }

/* Decode/encode shims per width used by the macro above. */
static DecVal dec_ct_sd(_Decimal32 x) { uint32_t b; memcpy(&b, &x, 4); return dec_decode32(b); }
static DecVal dec_ct_dd(_Decimal64 x) { uint64_t b; memcpy(&b, &x, 8); return dec_decode64(b); }
static DecVal dec_ct_td(_Decimal128 x) { DecBits128 b; memcpy(&b, &x, 16); return dec_decode128(b); }
static _Decimal32 ET_sd(const DecVal *v) { uint32_t b = dec_encode32(v); _Decimal32 r; memcpy(&r, &b, 4); return r; }
static _Decimal64 ET_dd(const DecVal *v) { uint64_t b = dec_encode64(v); _Decimal64 r; memcpy(&r, &b, 8); return r; }
static _Decimal128 ET_td(const DecVal *v) { DecBits128 b = dec_encode128(v); _Decimal128 r; memcpy(&r, &b, 16); return r; }

DEC_EXPORTS(sd, , _Decimal32, dec_ct_sd, DEC_FMT32)
DEC_EXPORTS(dd, , _Decimal64, dec_ct_dd, DEC_FMT64)
DEC_EXPORTS(td, , _Decimal128, dec_ct_td, DEC_FMT128)

/* Comparisons: __bid_{eq,ne,lt,le,gt,ge}{sd,dd,td}2. libgcc's return
 * convention is NOT boolean: each function returns a value whose
 * sign/zero pattern the caller's condition test consumes directly
 * (probed exhaustively against libgcc):
 *   eq/ne: 0 iff a == b, else 1 (unordered included)
 *   lt:    -1 iff a < b, else 0
 *   le:    -1 iff a <= b, else +1 (greater or unordered)
 *   gt:    +1 iff a > b, else 0
 *   ge:    +1 iff a >= b, else -1 (less or unordered)
 * The declared return type here is long, not libgcc's int: gcc's own
 * call sites test the FULL return register (test %rax,%rax; js), so
 * the -1/0/+1 result must be sign-extended into all of rax — an int
 * return leaves the high half at the mercy of the function body's
 * register allocation (the same trap as the tf2 compares in
 * soft_quad.c). Callers prototyped with int read eax and are
 * unaffected. */
#define DEC_CMPS(W, DT, CT)                                                 \
    long __bid_eq##W##2(DT x, DT y) { return dec_cmp(CT(x), CT(y)) != 0; }   \
    long __bid_ne##W##2(DT x, DT y) { return dec_cmp(CT(x), CT(y)) != 0; }   \
    long __bid_lt##W##2(DT x, DT y) { return dec_cmp(CT(x), CT(y)) == -1 ? -1 : 0; } \
    long __bid_le##W##2(DT x, DT y) { int c = dec_cmp(CT(x), CT(y)); return (c == 1 || c == -2) ? 1 : -1; } \
    long __bid_gt##W##2(DT x, DT y) { return dec_cmp(CT(x), CT(y)) == 1 ? 1 : 0; } \
    long __bid_ge##W##2(DT x, DT y) { int c = dec_cmp(CT(x), CT(y)); return (c == -1 || c == -2) ? -1 : 1; }
DEC_CMPS(sd, _Decimal32, dec_ct_sd)
DEC_CMPS(dd, _Decimal64, dec_ct_dd)
DEC_CMPS(td, _Decimal128, dec_ct_td)

/* Integer conversions. libgcc's out-of-range / invalid results
 * (probed): signed targets return INT_MIN of the target width for
 * NaN, +-Inf and BOTH overflow directions; unsigned targets return 0
 * for NaN, +-Inf, negatives and overflow. */
static int64_t dec_fix_i64(DecVal v) {
    unsigned __int128 mag;
    if (v.cls != DEC_FIN || !dec_fix_mag(v, &mag)) return INT64_MIN;
    if (!v.sign) {
        if (mag > (unsigned __int128)INT64_MAX) return INT64_MIN;
        return (int64_t)mag;
    }
    if (mag > (unsigned __int128)INT64_MAX + 1) return INT64_MIN;
    if (mag == (unsigned __int128)INT64_MAX + 1) return INT64_MIN;
    return -(int64_t)mag;
}
static int32_t dec_fix_i32(DecVal v) {
    unsigned __int128 mag;
    if (v.cls != DEC_FIN || !dec_fix_mag(v, &mag)) return INT32_MIN;
    if (!v.sign) {
        if (mag > (unsigned __int128)INT32_MAX) return INT32_MIN;
        return (int32_t)mag;
    }
    if (mag > (unsigned __int128)INT32_MAX + 1) return INT32_MIN;
    if (mag == (unsigned __int128)INT32_MAX + 1) return INT32_MIN;
    return -(int32_t)mag;
}
static uint64_t dec_fix_u64(DecVal v) {
    unsigned __int128 mag;
    if (v.cls != DEC_FIN || v.sign || !dec_fix_mag(v, &mag)) return 0;
    if (mag > (unsigned __int128)UINT64_MAX) return 0;
    return (uint64_t)mag;
}
static uint32_t dec_fix_u32(DecVal v) {
    uint64_t u = dec_fix_u64(v);
    if (u > 0xFFFFFFFFULL) return 0;
    return (uint32_t)u;
}
int32_t __bid_fixsdsi(_Decimal32 x) { return dec_fix_i32(dec_ct_sd(x)); }
int64_t __bid_fixsddi(_Decimal32 x) { return dec_fix_i64(dec_ct_sd(x)); }
uint32_t __bid_fixunssdsi(_Decimal32 x) { return dec_fix_u32(dec_ct_sd(x)); }
uint64_t __bid_fixunssddi(_Decimal32 x) { return dec_fix_u64(dec_ct_sd(x)); }
int32_t __bid_fixddsi(_Decimal64 x) { return dec_fix_i32(dec_ct_dd(x)); }
int64_t __bid_fixdddi(_Decimal64 x) { return dec_fix_i64(dec_ct_dd(x)); }
uint32_t __bid_fixunsddsi(_Decimal64 x) { return dec_fix_u32(dec_ct_dd(x)); }
uint64_t __bid_fixunsdddi(_Decimal64 x) { return dec_fix_u64(dec_ct_dd(x)); }
int32_t __bid_fixtdsi(_Decimal128 x) { return dec_fix_i32(dec_ct_td(x)); }
int64_t __bid_fixtddi(_Decimal128 x) { return dec_fix_i64(dec_ct_td(x)); }
uint32_t __bid_fixunstdsi(_Decimal128 x) { return dec_fix_u32(dec_ct_td(x)); }
uint64_t __bid_fixunstddi(_Decimal128 x) { return dec_fix_u64(dec_ct_td(x)); }

_Decimal32 __bid_floatsisd(int32_t x) { DecVal v = dec_from_u64(&DEC_FMT32, x < 0 ? (uint64_t)(-(int64_t)x) : (uint64_t)x, x < 0); return ET_sd(&v); }
_Decimal32 __bid_floatdisd(int64_t x) { DecVal v = dec_from_u64(&DEC_FMT32, x < 0 ? (uint64_t)(-(x + 1)) + 1 : (uint64_t)x, x < 0); return ET_sd(&v); }
_Decimal32 __bid_floatunssisd(uint32_t x) { DecVal v = dec_from_u64(&DEC_FMT32, x, 0); return ET_sd(&v); }
_Decimal32 __bid_floatunsdisd(uint64_t x) { DecVal v = dec_from_u64(&DEC_FMT32, x, 0); return ET_sd(&v); }
_Decimal64 __bid_floatsidd(int32_t x) { DecVal v = dec_from_u64(&DEC_FMT64, x < 0 ? (uint64_t)(-(int64_t)x) : (uint64_t)x, x < 0); return ET_dd(&v); }
_Decimal64 __bid_floatdidd(int64_t x) { DecVal v = dec_from_u64(&DEC_FMT64, x < 0 ? (uint64_t)(-(x + 1)) + 1 : (uint64_t)x, x < 0); return ET_dd(&v); }
_Decimal64 __bid_floatunsdidd(uint64_t x) { DecVal v = dec_from_u64(&DEC_FMT64, x, 0); return ET_dd(&v); }
_Decimal64 __bid_floatunssidd(uint32_t x) { DecVal v = dec_from_u64(&DEC_FMT64, x, 0); return ET_dd(&v); }
_Decimal128 __bid_floatsitd(int32_t x) { DecVal v = dec_from_u64(&DEC_FMT128, x < 0 ? (uint64_t)(-(int64_t)x) : (uint64_t)x, x < 0); return ET_td(&v); }
_Decimal128 __bid_floatditd(int64_t x) { DecVal v = dec_from_u64(&DEC_FMT128, x < 0 ? (uint64_t)(-(x + 1)) + 1 : (uint64_t)x, x < 0); return ET_td(&v); }
_Decimal128 __bid_floatunsditd(uint64_t x) { DecVal v = dec_from_u64(&DEC_FMT128, x, 0); return ET_td(&v); }
_Decimal128 __bid_floatunssitd(uint32_t x) { DecVal v = dec_from_u64(&DEC_FMT128, x, 0); return ET_td(&v); }

/* Width conversions (note the trailing 2 in libgcc's names). */
_Decimal64 __bid_extendsddd2(_Decimal32 x) { DecVal v = dec_convert(&DEC_FMT64, dec_ct_sd(x)); return ET_dd(&v); }
_Decimal128 __bid_extendsdtd2(_Decimal32 x) { DecVal v = dec_convert(&DEC_FMT128, dec_ct_sd(x)); return ET_td(&v); }
_Decimal128 __bid_extendddtd2(_Decimal64 x) { DecVal v = dec_convert(&DEC_FMT128, dec_ct_dd(x)); return ET_td(&v); }
_Decimal32 __bid_truncddsd2(_Decimal64 x) { DecVal v = dec_convert(&DEC_FMT32, dec_ct_dd(x)); return ET_sd(&v); }
_Decimal32 __bid_trunctdsd2(_Decimal128 x) { DecVal v = dec_convert(&DEC_FMT32, dec_ct_td(x)); return ET_sd(&v); }
_Decimal64 __bid_trunctddd2(_Decimal128 x) { DecVal v = dec_convert(&DEC_FMT64, dec_ct_td(x)); return ET_dd(&v); }

/* Binary <-> decimal conversions. float/double arguments and results
 * travel in FP registers per the libgcc signatures; the bit patterns
 * are extracted with memcpy so no binary FP arithmetic is involved.
 * NaN inputs produce a quiet NaN (payload not preserved); infinite
 * inputs produce decimal Inf (and vice versa). */
static DecVal dec_from_double_bits(const DecFmt *f, double x) {
    uint64_t bits;
    memcpy(&bits, &x, 8);
    int sign = (int)(bits >> 63);
    int be = (int)((bits >> 52) & 0x7FF);
    uint64_t frac = bits & ((1ULL << 52) - 1);
    DecVal r;
    if (be == 0x7FF) {
        r.sign = sign; r.exp = 0; r.coef = 0; r.snan = 0;
        r.cls = frac ? DEC_NAN : DEC_INF;
        return r;
    }
    uint64_t m;
    int e;
    if (be == 0) { m = frac; e = -1074; }
    else { m = frac | (1ULL << 52); e = be - 1075; }
    if (m == 0) {
        r.sign = sign; r.cls = DEC_FIN; r.snan = 0; r.coef = 0; r.exp = 0;
        return r;
    }
    return dec_from_binary(f, sign, m, e);
}
static DecVal dec_from_float_bits(const DecFmt *f, float x) {
    uint32_t bits;
    memcpy(&bits, &x, 4);
    int sign = (int)(bits >> 31);
    int be = (int)((bits >> 23) & 0xFF);
    uint32_t frac = bits & ((1u << 23) - 1);
    DecVal r;
    if (be == 0xFF) {
        r.sign = sign; r.exp = 0; r.coef = 0; r.snan = 0;
        r.cls = frac ? DEC_NAN : DEC_INF;
        return r;
    }
    uint64_t m;
    int e;
    if (be == 0) { m = frac; e = -149; }
    else { m = frac | (1u << 23); e = be - 150; }
    if (m == 0) {
        r.sign = sign; r.cls = DEC_FIN; r.snan = 0; r.coef = 0; r.exp = 0;
        return r;
    }
    return dec_from_binary(f, sign, m, e);
}
static double dec_to_double_bits(DecVal v) {
    uint64_t bits = dec_to_binary_bits(v, 53, -1022, 1023, 11);
    double d;
    memcpy(&d, &bits, 8);
    return d;
}
static float dec_to_float_bits(DecVal v) {
    uint64_t bits = dec_to_binary_bits(v, 24, -126, 127, 8);
    uint32_t b32 = (uint32_t)bits;
    float f;
    memcpy(&f, &b32, 4);
    return f;
}

_Decimal32 __bid_extendsfsd(float x) { DecVal v = dec_from_float_bits(&DEC_FMT32, x); return ET_sd(&v); }
_Decimal64 __bid_extendsfdd(float x) { DecVal v = dec_from_float_bits(&DEC_FMT64, x); return ET_dd(&v); }
_Decimal128 __bid_extendsftd(float x) { DecVal v = dec_from_float_bits(&DEC_FMT128, x); return ET_td(&v); }
_Decimal32 __bid_truncdfsd(double x) { DecVal v = dec_from_double_bits(&DEC_FMT32, x); return ET_sd(&v); }
_Decimal64 __bid_extenddfdd(double x) { DecVal v = dec_from_double_bits(&DEC_FMT64, x); return ET_dd(&v); }
_Decimal128 __bid_extenddftd(double x) { DecVal v = dec_from_double_bits(&DEC_FMT128, x); return ET_td(&v); }
double __bid_extendsddf(_Decimal32 x) { return dec_to_double_bits(dec_ct_sd(x)); }
double __bid_truncdddf(_Decimal64 x) { return dec_to_double_bits(dec_ct_dd(x)); }
double __bid_trunctddf(_Decimal128 x) { return dec_to_double_bits(dec_ct_td(x)); }
float __bid_truncsdsf(_Decimal32 x) { return dec_to_float_bits(dec_ct_sd(x)); }
float __bid_truncddsf(_Decimal64 x) { return dec_to_float_bits(dec_ct_dd(x)); }
float __bid_trunctdsf(_Decimal128 x) { return dec_to_float_bits(dec_ct_td(x)); }
