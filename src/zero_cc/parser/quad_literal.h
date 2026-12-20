/* quad_literal.h - wide literal conversion (binary128 and x87 extended).
 *
 * The lexer reduces every float literal to a double (strtod), which is
 * not enough for __float128 / _Float128 / _Float64x constants: the
 * 128-bit pattern must come from the literal TEXT. This converter
 * parses the token text (the suffix is ignored - scanning stops at
 * the first character that cannot belong to the number) with a small
 * fixed bignum and rounds to nearest-even, including subnormals.
 * Decimal and hex float forms are supported.
 */
#ifndef ZERO_CC_PARSER_QUAD_LITERAL_H
#define ZERO_CC_PARSER_QUAD_LITERAL_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define ZC_BN_LIMBS 6 /* 384 bits */

typedef struct {
    uint64_t w[ZC_BN_LIMBS]; /* little-endian */
} zc_bn;

static inline void zc_bn_zero(zc_bn *b) { memset(b->w, 0, sizeof(b->w)); }

static inline int zc_bn_bitlen(const zc_bn *b) {
    for (int i = ZC_BN_LIMBS - 1; i >= 0; i--) {
        if (b->w[i]) {
            int n = i * 64;
            uint64_t v = b->w[i];
            while (v) { n++; v >>= 1; }
            return n;
        }
    }
    return 0;
}

static inline int zc_bn_is_zero(const zc_bn *b) { return zc_bn_bitlen(b) == 0; }

/* b = b * m + a (m, a small); returns nonzero on overflow past 384 bits. */
static inline int zc_bn_mul_add_small(zc_bn *b, uint32_t m, uint32_t a) {
    unsigned __int128 carry = a;
    for (int i = 0; i < ZC_BN_LIMBS; i++) {
        unsigned __int128 t = (unsigned __int128)b->w[i] * m + carry;
        b->w[i] = (uint64_t)t;
        carry = t >> 64;
    }
    return carry != 0;
}

/* b *= m (64-bit multiplier); caller guarantees headroom. */
static inline void zc_bn_mul_u64(zc_bn *b, uint64_t m) {
    unsigned __int128 carry = 0;
    for (int i = 0; i < ZC_BN_LIMBS; i++) {
        unsigned __int128 t = (unsigned __int128)b->w[i] * m + carry;
        b->w[i] = (uint64_t)t;
        carry = t >> 64;
    }
}

/* b /= m; returns the remainder. */
static inline uint64_t zc_bn_div_u64(zc_bn *b, uint64_t m) {
    unsigned __int128 rem = 0;
    for (int i = ZC_BN_LIMBS - 1; i >= 0; i--) {
        unsigned __int128 cur = (rem << 64) | b->w[i];
        b->w[i] = (uint64_t)(cur / m);
        rem = cur % m;
    }
    return (uint64_t)rem;
}

/* b >>= n, folding shifted-out bits into *sticky. */
static inline void zc_bn_shr(zc_bn *b, int n, int *sticky) {
    if (n <= 0) return;
    int limbs = n / 64, bits = n % 64;
    for (int i = 0; i < limbs && i < ZC_BN_LIMBS; i++)
        if (b->w[i]) *sticky = 1;
    if (bits) {
        int top = (limbs < ZC_BN_LIMBS) ? limbs : ZC_BN_LIMBS - 1;
        if (b->w[top] & ((bits == 64) ? ~0ULL : ((1ULL << bits) - 1))) *sticky = 1;
    }
    for (int i = 0; i < ZC_BN_LIMBS; i++) {
        uint64_t lo = (i + limbs < ZC_BN_LIMBS) ? b->w[i + limbs] : 0;
        uint64_t hi = 0;
        if (bits && i + limbs + 1 < ZC_BN_LIMBS) hi = b->w[i + limbs + 1];
        b->w[i] = bits ? ((lo >> bits) | (hi << (64 - bits))) : lo;
    }
}

/* b <<= n; caller guarantees headroom. */
static inline void zc_bn_shl(zc_bn *b, int n) {
    if (n <= 0) return;
    int limbs = n / 64, bits = n % 64;
    for (int i = ZC_BN_LIMBS - 1; i >= 0; i--) {
        uint64_t hi = (i - limbs >= 0) ? b->w[i - limbs] : 0;
        uint64_t lo = 0;
        if (bits && i - limbs - 1 >= 0) lo = b->w[i - limbs - 1];
        b->w[i] = (hi << bits) | (bits ? (lo >> (64 - bits)) : 0);
    }
}

/* Extract the top bits of b above position `shift` as a 128-bit value,
 * and compare the dropped remainder against half of the drop unit:
 * *cmp = -1 (below half), 0 (exactly half), 1 (above half).
 * `inexact` (a known nonzero tail below bit 0) breaks exact-half up. */
static inline unsigned __int128 zc_bn_extract(const zc_bn *b, int shift, int inexact, int *cmp) {
    if (shift < 0) {
        zc_bn t = *b;
        zc_bn_shl(&t, -shift);
        *cmp = -1;
        return ((unsigned __int128)t.w[1] << 64) | t.w[0];
    }
    if (shift > ZC_BN_LIMBS * 64) {
        *cmp = -1;
        return 0;
    }
    int limb = shift / 64, bits = shift % 64;
    uint64_t lo = (limb < ZC_BN_LIMBS) ? b->w[limb] : 0;
    uint64_t mid = (limb + 1 < ZC_BN_LIMBS) ? b->w[limb + 1] : 0;
    uint64_t hi = (limb + 2 < ZC_BN_LIMBS) ? b->w[limb + 2] : 0;
    unsigned __int128 sig = ((unsigned __int128)mid << 64) | lo;
    if (bits) sig = (sig >> bits) | ((unsigned __int128)hi << (128 - bits));
    /* half = bit (shift-1); sticky = any bit below it */
    int half_set = 0, sticky = inexact;
    if (shift >= 1) {
        int hb = shift - 1;
        half_set = (int)((b->w[hb / 64] >> (hb % 64)) & 1ULL);
        for (int i = 0; i < hb / 64; i++) if (b->w[i]) sticky = 1;
        int rem_bits = hb % 64;
        if (rem_bits && (b->w[hb / 64] & ((1ULL << rem_bits) - 1))) sticky = 1;
    }
    *cmp = half_set ? (sticky ? 1 : 0) : -1;
    return sig;
}

/* Pack sign / leading-bit exponent E / 113-bit significand into the
 * binary128 bit pattern (handles the subnormal encoding when the
 * significand lost its implicit bit at E == -16382). */
static inline void zc_bn_pack128(int sign, int32_t E, unsigned __int128 sig,
                                 uint64_t *lo, uint64_t *hi) {
    uint64_t h;
    if (sig >= ((unsigned __int128)1 << 112)) {
        uint32_t field = (uint32_t)(E + 16383);
        unsigned __int128 frac = sig & ((((unsigned __int128)1) << 112) - 1);
        h = ((uint64_t)sign << 63) | ((uint64_t)field << 48) | (uint64_t)(frac >> 64);
        *lo = (uint64_t)frac;
    } else {
        h = ((uint64_t)sign << 63) | (uint64_t)(sig >> 64);
        *lo = (uint64_t)sig;
    }
    *hi = h;
}

static inline void zc_wide_literal_zero(bool x87, int sign, uint64_t *lo, uint64_t *hi) {
    *lo = 0;
    *hi = (uint64_t)sign << (x87 ? 15 : 63);
}

static inline void zc_wide_literal_inf(bool x87, int sign, uint64_t *lo, uint64_t *hi) {
    zc_wide_literal_zero(x87, sign, lo, hi);
    if (x87) {
        *lo = UINT64_C(0x8000000000000000);
        *hi |= UINT64_C(0x7FFF);
    } else {
        *hi |= UINT64_C(0x7FFF) << 48;
    }
}

/* Round the exact input directly to the destination precision. Both formats
 * have the same exponent range; x87 stores the leading bit explicitly. */
static inline void zc_bn_to_wide_literal(bool x87, int sign, zc_bn *B, int scale, int inexact,
                                         uint64_t *lo, uint64_t *hi) {
    if (zc_bn_is_zero(B)) { zc_wide_literal_zero(x87, sign, lo, hi); return; }
    const int bits = x87 ? 64 : 113;
    const unsigned __int128 normal_bit = (unsigned __int128)1 << (bits - 1);
    int p = zc_bn_bitlen(B) - 1;
    int32_t E = (int32_t)(p + scale);
    if (E > 16383) { zc_wide_literal_inf(x87, sign, lo, hi); return; }
    int shift = p - (bits - 1);
    if (E < -16382) {
        shift += (-16382 - E);
        E = -16382;
    }
    int cmp = -1;
    unsigned __int128 sig = zc_bn_extract(B, shift, inexact, &cmp);
    if (cmp > 0 || (cmp == 0 && (sig & 1))) {
        sig++;
        if (sig == normal_bit * 2) {
            sig >>= 1;
            E++;
            if (E > 16383) { zc_wide_literal_inf(x87, sign, lo, hi); return; }
        }
    }
    if (x87) {
        *lo = (uint64_t)sig;
        *hi = ((uint64_t)sign << 15) | (sig < normal_bit ? 0 : (uint64_t)(E + 16383));
    } else {
        zc_bn_pack128(sign, E, sig, lo, hi);
    }
}

static inline int zc_hexval(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

/* The suffix may follow the number. High word semantics depend on x87:
 * the low 16 bits hold sign/exponent, with zero padding above them. */
static inline bool zc_wide_from_literal(const char *s, size_t len, bool x87,
                                          uint64_t *lo, uint64_t *hi) {
    size_t i = 0;
    int sign = 0;
    if (i < len && (s[i] == '+' || s[i] == '-')) { sign = (s[i] == '-'); i++; }
    zc_bn B;
    zc_bn_zero(&B);
    int inexact = 0;

    if (i + 1 < len && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X')) {
        /* Hex float: value = B * 2^e2 exactly. */
        i += 2;
        int digits = 0, frac_bits = 0, seen_dot = 0, kept = 0, any_digit = 0;
        for (; i < len; i++) {
            char ch = s[i];
            if (ch == '\'') continue;
            if (ch == '.') { if (seen_dot) break; seen_dot = 1; continue; }
            int d = zc_hexval(ch);
            if (d < 0) break;
            any_digit = 1;
            if (zc_bn_is_zero(&B) && d == 0) {
                /* Leading zero: free, except fraction zeros scale. */
                if (seen_dot) frac_bits += 4;
                continue;
            }
            digits++;
            if (seen_dot) frac_bits += 4;
            if (kept < 90) { zc_bn_mul_add_small(&B, 16, (uint32_t)d); kept++; }
            else {
                if (d) inexact = 1;
                frac_bits -= 4; /* a dropped digit scales B by 2^-4 */
            }
        }
        if (!any_digit) return false;
        (void)digits;
        long e2 = -(long)frac_bits;
        if (i < len && (s[i] == 'p' || s[i] == 'P')) {
            i++;
            int esign = 1;
            if (i < len && (s[i] == '+' || s[i] == '-')) { esign = (s[i] == '-') ? -1 : 1; i++; }
            long v = 0;
            for (; i < len && s[i] >= '0' && s[i] <= '9'; i++) {
                if (v < 1000000) v = v * 10 + (s[i] - '0');
            }
            e2 += esign * v;
        }
        zc_bn_to_wide_literal(x87, sign, &B, (int)e2, inexact, lo, hi);
        return true;
    }

    /* Decimal. */
    long exp10 = 0;
    long frac_digits = 0;
    int digits = 0, seen_dot = 0, kept = 0;
    size_t j = i;
    for (; j < len; j++) {
        char ch = s[j];
        if (ch == '\'') continue;
        if (ch == '.') { if (seen_dot) break; seen_dot = 1; continue; }
        if (ch < '0' || ch > '9') break;
        int d = ch - '0';
        if (zc_bn_is_zero(&B) && d == 0 && !seen_dot) { /* leading zeros */ }
        else if (zc_bn_is_zero(&B) && d == 0 && seen_dot) { frac_digits++; continue; }
        digits++;
        if (seen_dot) frac_digits++;
        if (kept < 110) { zc_bn_mul_add_small(&B, 10, (uint32_t)d); kept++; }
        else {
            /* A dropped digit (either side of the point) means the
             * kept integer B is D / 10^dropped: compensate in exp10.
             * (frac_digits already counted it; the +1 here is the
             * scale correction, not a position count.) */
            if (d) inexact = 1;
            exp10++;
        }
    }
    if (digits == 0 && zc_bn_is_zero(&B)) {
        /* All-zero mantissa (e.g. "0.0e999"): still a valid literal. */
        int any = 0;
        for (size_t k = i; k < j; k++) if (s[k] >= '0' && s[k] <= '9') any = 1;
        if (!any) return false;
        zc_wide_literal_zero(x87, sign, lo, hi);
        return true;
    }
    if (j < len && (s[j] == 'e' || s[j] == 'E')) {
        size_t k = j + 1;
        int esign = 1;
        if (k < len && (s[k] == '+' || s[k] == '-')) { esign = (s[k] == '-') ? -1 : 1; k++; }
        long v = 0; int any = 0;
        for (; k < len && s[k] >= '0' && s[k] <= '9'; k++) {
            if (v < 1000000) v = v * 10 + (s[k] - '0');
            any = 1;
        }
        if (any) exp10 += esign * v;
    }
    exp10 -= frac_digits;
    if (zc_bn_is_zero(&B)) { zc_wide_literal_zero(x87, sign, lo, hi); return true; }
    /* Decimal magnitude short-circuits: value < 10^(digits+exp10). */
    long mag = exp10 + digits;
    if (mag > 4933 + 40) { zc_wide_literal_inf(x87, sign, lo, hi); return true; }
    if (mag < -4966 - 50) { zc_wide_literal_zero(x87, sign, lo, hi); return true; }
    /* Scale B by 10^exp10 in chunks of 10^19, maintaining the
     * invariant value = B * 2^scale * 10^e. Multiplication shifts
     * right for headroom (sticky into `inexact`); division refills
     * B by shifting up BEFORE dividing, so the truncation remainder
     * (< 1 unit of B's bit 0, with B kept >= 2^288) always lands far
     * below the extraction round bit and only feeds `inexact`. */
    int scale = 0;
    long e = exp10;
    while (e > 0) {
        int chunk = (e >= 19) ? 19 : (int)e;
        uint64_t m = 1;
        for (int t = 0; t < chunk; t++) m *= 10ULL;
        if (zc_bn_bitlen(&B) > ZC_BN_LIMBS * 64 - 64) {
            int st = 0;
            zc_bn_shr(&B, 64, &st);
            if (st) inexact = 1;
            scale += 64;
        }
        zc_bn_mul_u64(&B, m);
        e -= chunk;
    }
    while (e < 0) {
        int chunk = (-e >= 19) ? 19 : (int)(-e);
        uint64_t m = 1;
        for (int t = 0; t < chunk; t++) m *= 10ULL;
        while (zc_bn_bitlen(&B) < 288) { zc_bn_shl(&B, 64); scale -= 64; }
        if (zc_bn_div_u64(&B, m) != 0) inexact = 1;
        e += chunk;
    }
    zc_bn_to_wide_literal(x87, sign, &B, scale, inexact, lo, hi);
    return true;
}

static inline bool zc_binary128_from_literal(const char *s, size_t len,
                                             uint64_t *lo, uint64_t *hi) {
    return zc_wide_from_literal(s, len, false, lo, hi);
}

static inline bool zc_ext80_from_literal(const char *s, size_t len,
                                         uint64_t *lo, uint64_t *hi) {
    return zc_wide_from_literal(s, len, true, lo, hi);
}

#endif /* ZERO_CC_PARSER_QUAD_LITERAL_H */
