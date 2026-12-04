/* quad_fold.h - host-side IEEE binary128 arithmetic for the frontend
 * constant folder (static initializers of __float128 objects).
 *
 * A faithful port of the zero_rt soft_quad.c cores (same algorithms,
 * same rounding), renamed zc_qf_*: the runtime implementations were
 * verified bit-exact against libquadmath, and this port is verified
 * the same way, so a constant folded at compile time matches the
 * value the __*tf3 helpers compute at run time.
 *
 * Representation: unsigned __int128 bit pattern
 *   bit 127     : sign
 *   bits 126..112: 15-bit biased exponent (bias 16383)
 *   bits 111..0 : 112-bit significand (implicit leading 1 for normals)
 *
 * The public API works on (lo, hi) uint64_t pairs, matching the
 * zc_quad_* helpers in init_common.c. */
#ifndef ZERO_CC_QUAD_FOLD_H
#define ZERO_CC_QUAD_FOLD_H

#include <stdint.h>
#include <string.h>

typedef unsigned __int128 zc_qf_t;

typedef union { double d; uint64_t u; } zc_qf_df_u;
typedef union { float f; uint32_t u; } zc_qf_sf_u;

static inline uint64_t zc_qf_d2u(double d) { zc_qf_df_u x; x.d = d; return x.u; }
static inline double zc_qf_u2d(uint64_t u) { zc_qf_df_u x; x.u = u; return x.d; }
static inline uint32_t zc_qf_f2u(float f) { zc_qf_sf_u x; x.f = f; return x.u; }
static inline float zc_qf_u2f(uint32_t u) { zc_qf_sf_u x; x.u = u; return x.f; }

#define ZC_QF_EXP_BIAS  16383
#define ZC_QF_EXP_MASK  0x7FFFU
#define ZC_QF_SIGN_BIT  ((zc_qf_t)1 << 127)
#define ZC_QF_FRAC_BITS 112
#define ZC_QF_FRAC_MASK (((zc_qf_t)1 << 112) - 1)
#define ZC_QF_IMP_BIT   ((zc_qf_t)1 << 112)
#define ZC_QF_QNAN      (((zc_qf_t)0x7FFFU << 112) | ((zc_qf_t)1 << 111))
#define ZC_QF_EMIN (-16382)
#define ZC_QF_EMAX 16383

static void zc_qf_normalize(int32_t *e, zc_qf_t *sig);

static inline int zc_qf_is_nan(zc_qf_t a) {
    uint32_t exp = (uint32_t)((a >> 112) & ZC_QF_EXP_MASK);
    zc_qf_t frac = a & ZC_QF_FRAC_MASK;
    return (exp == ZC_QF_EXP_MASK) && (frac != 0);
}

static inline zc_qf_t zc_qf_pack(uint32_t sign, uint32_t exp, zc_qf_t frac) {
    return ((zc_qf_t)(sign & 1) << 127) | ((zc_qf_t)(exp & ZC_QF_EXP_MASK) << 112) | (frac & ZC_QF_FRAC_MASK);
}

static inline zc_qf_t zc_qf_join(uint64_t lo, uint64_t hi) {
    return ((zc_qf_t)hi << 64) | (zc_qf_t)lo;
}
static inline void zc_qf_split(zc_qf_t a, uint64_t *lo, uint64_t *hi) {
    *lo = (uint64_t)a;
    *hi = (uint64_t)(a >> 64);
}

/* ---- conversions ---- */

static double zc_qf_to_double(zc_qf_t a) {
    uint32_t sign = (uint32_t)(a >> 127);
    int32_t exp = (int32_t)((a >> 112) & ZC_QF_EXP_MASK);
    zc_qf_t frac = a & ZC_QF_FRAC_MASK;

    if (exp == (int32_t)ZC_QF_EXP_MASK) {
        if (frac != 0) {
            uint64_t df_frac = (uint64_t)(frac >> 60) | 0x0008000000000000ULL;
            return zc_qf_u2d(((uint64_t)sign << 63) | (0x7FFULL << 52) | df_frac);
        }
        return zc_qf_u2d(((uint64_t)sign << 63) | (0x7FFULL << 52));
    }
    if (exp == 0 && frac == 0) {
        return zc_qf_u2d((uint64_t)sign << 63);
    }
    int32_t df_exp = exp - ZC_QF_EXP_BIAS + 1023;
    if (df_exp >= 0x7FF) {
        return zc_qf_u2d(((uint64_t)sign << 63) | (0x7FFULL << 52));
    }
    if (df_exp <= 0) {
        /* Subnormal double (or zero): round the 113-bit significand
         * into the 52-bit subnormal field with RNE. */
        zc_qf_t sig = ZC_QF_IMP_BIT | frac;
        int shift = 60 + (1 - df_exp);
        if (shift > 114) return zc_qf_u2d((uint64_t)sign << 63);
        uint64_t kept = (uint64_t)(sig >> shift);
        zc_qf_t rem = sig & (((zc_qf_t)1 << shift) - 1);
        zc_qf_t half = (zc_qf_t)1 << (shift - 1);
        if (rem > half || (rem == half && (kept & 1))) kept++;
        return zc_qf_u2d(((uint64_t)sign << 63) | kept);
    }
    uint64_t df_frac = (uint64_t)(frac >> 60);
    uint64_t round_bit = (uint64_t)((frac >> 59) & 1);
    uint64_t sticky = ((frac & (((zc_qf_t)1 << 59) - 1)) != 0) ? 1 : 0;
    if (round_bit && (sticky || (df_frac & 1))) {
        df_frac++;
        if (df_frac >= (1ULL << 52)) {
            df_frac = 0;
            df_exp++;
            if (df_exp >= 0x7FF) {
                return zc_qf_u2d(((uint64_t)sign << 63) | (0x7FFULL << 52));
            }
        }
    }
    return zc_qf_u2d(((uint64_t)sign << 63) | ((uint64_t)df_exp << 52) | df_frac);
}

static float zc_qf_to_float(zc_qf_t a) {
    /* Direct 113 -> 24-bit rounding (going through double would
     * double-round on values near a float midpoint). */
    uint32_t sign = (uint32_t)(a >> 127);
    uint32_t exp = (uint32_t)((a >> 112) & ZC_QF_EXP_MASK);
    zc_qf_t frac = a & ZC_QF_FRAC_MASK;
    if (exp == ZC_QF_EXP_MASK) {
        if (frac) {
            uint32_t payload = (uint32_t)(frac >> 88);
            return zc_qf_u2f(((uint64_t)sign << 31) | 0x7F800000U | 0x400000U | (payload & 0x3FFFFFU));
        }
        return zc_qf_u2f(((uint64_t)sign << 31) | 0x7F800000U);
    }
    if (exp == 0 && frac == 0) return zc_qf_u2f((uint64_t)sign << 31);
    int32_t e; zc_qf_t sig;
    if (exp == 0) { e = ZC_QF_EMIN; sig = frac; }
    else { e = (int32_t)exp - ZC_QF_EXP_BIAS; sig = ZC_QF_IMP_BIT | frac; }
    zc_qf_normalize(&e, &sig);
    int32_t fe = e + 127;
    int drop = (fe >= 1) ? 89 : 89 + (1 - fe);
    if (drop > 114) return zc_qf_u2f((uint64_t)sign << 31);
    uint32_t kept = (uint32_t)(sig >> drop);
    zc_qf_t rem = sig & (((zc_qf_t)1 << drop) - 1);
    zc_qf_t half = (zc_qf_t)1 << (drop - 1);
    if (rem > half || (rem == half && (kept & 1))) {
        kept++;
        if (fe >= 1 && kept >= (1U << 24)) { kept >>= 1; fe++; }
    }
    if (fe >= 255) return zc_qf_u2f(((uint64_t)sign << 31) | 0x7F800000U);
    if (fe >= 1) return zc_qf_u2f(((uint64_t)sign << 31) | ((uint32_t)fe << 23) | (kept & 0x7FFFFFU));
    return zc_qf_u2f(((uint64_t)sign << 31) | kept);
}

static zc_qf_t zc_qf_from_u64(uint64_t a) {
    if (a == 0) return 0;
    int msb = 63;
    while (msb > 0 && ((a >> msb) & 1ULL) == 0) msb--;
    zc_qf_t frac = ((zc_qf_t)a << (ZC_QF_FRAC_BITS - msb)) & ZC_QF_FRAC_MASK;
    return zc_qf_pack(0, (uint32_t)(ZC_QF_EXP_BIAS + msb), frac);
}

static zc_qf_t zc_qf_from_i64(int64_t a) {
    if (a == 0) return 0;
    uint32_t sign = (a < 0) ? 1U : 0U;
    uint64_t ua = (a < 0) ? (0ULL - (uint64_t)a) : (uint64_t)a;
    return zc_qf_from_u64(ua) | ((zc_qf_t)sign << 127);
}

static uint64_t zc_qf_to_u64(zc_qf_t a) {
    uint32_t sign = (uint32_t)(a >> 127);
    int32_t exp = (int32_t)((a >> 112) & ZC_QF_EXP_MASK) - ZC_QF_EXP_BIAS;
    if (sign || exp < 0) return 0;
    if (exp >= 64) return ~0ULL;
    zc_qf_t sig = ZC_QF_IMP_BIT | (a & ZC_QF_FRAC_MASK);
    return (uint64_t)(sig >> (ZC_QF_FRAC_BITS - exp));
}

static int64_t zc_qf_to_i64(zc_qf_t a) {
    uint32_t sign = (uint32_t)(a >> 127);
    int32_t exp = (int32_t)((a >> 112) & ZC_QF_EXP_MASK) - ZC_QF_EXP_BIAS;
    if (exp < 0) return 0;
    if (exp >= 63) return sign ? INT64_MIN : INT64_MAX;
    zc_qf_t sig = ZC_QF_IMP_BIT | (a & ZC_QF_FRAC_MASK);
    uint64_t v = (uint64_t)(sig >> (ZC_QF_FRAC_BITS - exp));
    return sign ? -(int64_t)v : (int64_t)v;
}

/* ---- arithmetic cores ----
 * Unpacked form: value = sig * 2^(e - 112), sig a 113-bit unsigned
 * (implicit bit set for normals; subnormals use e = -16382 with
 * sig < 2^112). Working form W = sig << 3 (116 bits, value =
 * W * 2^(E - 115)) leaves the low 3 bits as round/guard/sticky room. */

/* Shift v right by n (0..127), OR-ing any shifted-out 1-bit into *sticky. */
static zc_qf_t zc_qf_shr_sticky(zc_qf_t v, int n, int *sticky) {
    if (n <= 0) return v;
    if (n >= 128) { if (v) *sticky = 1; return 0; }
    if (v & (((zc_qf_t)1 << n) - 1)) *sticky = 1;
    return v >> n;
}

/* Round a normalized working significand to 113 bits (RNE) and pack.
 * W has value = W * 2^(E - 115); sticky bits are already folded into
 * W's bit 0 by the caller. Handles overflow to Inf and gradual
 * underflow into the subnormal range. */
static zc_qf_t zc_qf_round_pack(uint32_t sign, int32_t E, zc_qf_t W) {
    if (W == 0) return (zc_qf_t)sign << 127;
    if (E < ZC_QF_EMIN) {
        int sticky = 0;
        W = zc_qf_shr_sticky(W, ZC_QF_EMIN - E, &sticky);
        W |= (zc_qf_t)(sticky != 0);
        E = ZC_QF_EMIN;
        if (W == 0) return (zc_qf_t)sign << 127;
    }
    if (W >= ((zc_qf_t)1 << 116)) {
        int sticky = (int)(W & 1);
        W = (W >> 1) | (zc_qf_t)sticky;
        E++;
    }
    zc_qf_t sig = W >> 3;
    zc_qf_t rem = W & 7;
    if (rem > 4 || (rem == 4 && (sig & 1))) {
        sig++;
        if (sig >= ((zc_qf_t)1 << 113)) { sig >>= 1; E++; }
    }
    if (E > ZC_QF_EMAX) return zc_qf_pack(sign, ZC_QF_EXP_MASK, 0); /* Inf */
    if (sig >= ZC_QF_IMP_BIT) return zc_qf_pack(sign, (uint32_t)(E + ZC_QF_EXP_BIAS), sig & ZC_QF_FRAC_MASK);
    return zc_qf_pack(sign, 0, sig); /* subnormal (only reachable at E == EMIN) */
}

/* Split a quad into sign / class / unpacked (e, sig). cls: 0 finite,
 * 1 zero, 2 inf, 3 nan. */
static void zc_qf_unpack(zc_qf_t a, uint32_t *sign, int *cls, int32_t *e, zc_qf_t *sig) {
    *sign = (uint32_t)(a >> 127);
    uint32_t exp = (uint32_t)((a >> 112) & ZC_QF_EXP_MASK);
    zc_qf_t frac = a & ZC_QF_FRAC_MASK;
    if (exp == ZC_QF_EXP_MASK) { *cls = frac ? 3 : 2; *e = 0; *sig = 0; return; }
    if (exp == 0 && frac == 0) { *cls = 1; *e = 0; *sig = 0; return; }
    *cls = 0;
    if (exp == 0) { *e = ZC_QF_EMIN; *sig = frac; }
    else { *e = (int32_t)exp - ZC_QF_EXP_BIAS; *sig = ZC_QF_IMP_BIT | frac; }
}

static void zc_qf_normalize(int32_t *e, zc_qf_t *sig) {
    if (*sig >= ZC_QF_IMP_BIT || *sig == 0) return;
    int shift = 0;
    zc_qf_t s = *sig;
    while (s < ZC_QF_IMP_BIT) { s <<= 1; shift++; }
    *sig = s;
    *e -= shift;
}

static zc_qf_t zc_qf_addsub(zc_qf_t a, zc_qf_t b, int negate_b) {
    uint32_t sa, sb; int ca, cb; int32_t ea, eb; zc_qf_t siga, sigb;
    zc_qf_unpack(a, &sa, &ca, &ea, &siga);
    zc_qf_unpack(b, &sb, &cb, &eb, &sigb);
    if (negate_b) sb ^= 1;
    if (ca == 3 || cb == 3) return ZC_QF_QNAN;
    if (ca == 2 || cb == 2) {
        if (ca == 2 && cb == 2 && sa != sb) return ZC_QF_QNAN;
        return zc_qf_pack(ca == 2 ? sa : sb, ZC_QF_EXP_MASK, 0);
    }
    if (ca == 1 && cb == 1) return (zc_qf_t)((sa == sb) ? sa : 0) << 127;
    if (ca == 1) return zc_qf_pack(sb, (uint32_t)((b >> 112) & ZC_QF_EXP_MASK), b & ZC_QF_FRAC_MASK);
    if (cb == 1) return a;
    zc_qf_t Wa = siga << 3, Wb = sigb << 3;
    if (ea < eb || (ea == eb && Wa < Wb)) {
        int32_t te = ea; ea = eb; eb = te;
        zc_qf_t tw = Wa; Wa = Wb; Wb = tw;
        uint32_t ts = sa; sa = sb; sb = ts;
    }
    int sticky = 0;
    Wb = zc_qf_shr_sticky(Wb, ea - eb, &sticky);
    Wb |= (zc_qf_t)(sticky != 0);
    zc_qf_t W;
    if (sa == sb) {
        W = Wa + Wb;
    } else {
        W = Wa - Wb;
        if (W == 0) return 0; /* exact cancellation -> +0 (RNE) */
        while (W < ((zc_qf_t)1 << 115)) { W <<= 1; ea--; }
    }
    return zc_qf_round_pack(sa, ea, W);
}

/* Full 128x128 -> 256 product as four 64-bit limbs (little-endian). */
static void zc_qf_mul256(zc_qf_t a, zc_qf_t b, uint64_t w[4]) {
    uint64_t a0 = (uint64_t)a, a1 = (uint64_t)(a >> 64);
    uint64_t b0 = (uint64_t)b, b1 = (uint64_t)(b >> 64);
    zc_qf_t p00 = (zc_qf_t)a0 * b0, p01 = (zc_qf_t)a0 * b1;
    zc_qf_t p10 = (zc_qf_t)a1 * b0, p11 = (zc_qf_t)a1 * b1;
    w[0] = (uint64_t)p00;
    zc_qf_t t = (p00 >> 64) + (uint64_t)p01 + (uint64_t)p10;
    w[1] = (uint64_t)t;
    zc_qf_t t2 = (t >> 64) + (p01 >> 64) + (p10 >> 64) + (uint64_t)p11;
    w[2] = (uint64_t)t2;
    w[3] = (uint64_t)((t2 >> 64) + (p11 >> 64));
}

static zc_qf_t zc_qf_mul_core(zc_qf_t a, zc_qf_t b) {
    uint32_t sa, sb; int ca, cb; int32_t ea, eb; zc_qf_t siga, sigb;
    zc_qf_unpack(a, &sa, &ca, &ea, &siga);
    zc_qf_unpack(b, &sb, &cb, &eb, &sigb);
    uint32_t sign = sa ^ sb;
    if (ca == 3 || cb == 3) return ZC_QF_QNAN;
    if ((ca == 2 && cb == 1) || (ca == 1 && cb == 2)) return ZC_QF_QNAN;
    if (ca == 2 || cb == 2) return zc_qf_pack(sign, ZC_QF_EXP_MASK, 0);
    if (ca == 1 || cb == 1) return (zc_qf_t)sign << 127;
    zc_qf_normalize(&ea, &siga);
    zc_qf_normalize(&eb, &sigb);
    uint64_t w[4];
    zc_qf_mul256(siga, sigb, w);
    /* P = siga*sigb is 226 bits; W = P >> 109 (117 bits), sticky below. */
    zc_qf_t W = ((zc_qf_t)w[3] << 83) | ((zc_qf_t)w[2] << 19) | (zc_qf_t)(w[1] >> 45);
    int sticky = (w[0] != 0) || ((w[1] & ((1ULL << 45) - 1)) != 0);
    W |= (zc_qf_t)(sticky != 0);
    return zc_qf_round_pack(sign, ea + eb, W);
}

static zc_qf_t zc_qf_div_core(zc_qf_t a, zc_qf_t b) {
    uint32_t sa, sb; int ca, cb; int32_t ea, eb; zc_qf_t siga, sigb;
    zc_qf_unpack(a, &sa, &ca, &ea, &siga);
    zc_qf_unpack(b, &sb, &cb, &eb, &sigb);
    uint32_t sign = sa ^ sb;
    if (ca == 3 || cb == 3) return ZC_QF_QNAN;
    if ((ca == 2 && cb == 2) || (ca == 1 && cb == 1)) return ZC_QF_QNAN;
    if (ca == 2 || cb == 1) return zc_qf_pack(sign, ZC_QF_EXP_MASK, 0);
    if (cb == 2 || ca == 1) return (zc_qf_t)sign << 127;
    zc_qf_normalize(&ea, &siga);
    zc_qf_normalize(&eb, &sigb);
    /* Restoring division: Q = floor(siga * 2^k / sigb) must land in
     * [2^115, 2^116); k = 115 when siga >= sigb, else 116. A nonzero
     * final remainder folds into Q's sticky bit 0. */
    int k = (siga >= sigb) ? 115 : 116;
    zc_qf_t r = 0, q = 0;
    for (int i = 112; i >= 0; i--) {
        r = (r << 1) | ((siga >> i) & 1); q <<= 1;
        if (r >= sigb) { r -= sigb; q |= 1; }
    }
    for (int i = 0; i < k; i++) {
        r <<= 1; q <<= 1;
        if (r >= sigb) { r -= sigb; q |= 1; }
    }
    if (r != 0) q |= 1;
    return zc_qf_round_pack(sign, ea - eb - (k - 115), q);
}

/* ---- public (lo, hi) pair API ---- */

static inline void zc_qf_add(uint64_t alo, uint64_t ahi, uint64_t blo, uint64_t bhi,
                             uint64_t *lo, uint64_t *hi) {
    zc_qf_split(zc_qf_addsub(zc_qf_join(alo, ahi), zc_qf_join(blo, bhi), 0), lo, hi);
}
static inline void zc_qf_sub(uint64_t alo, uint64_t ahi, uint64_t blo, uint64_t bhi,
                             uint64_t *lo, uint64_t *hi) {
    zc_qf_split(zc_qf_addsub(zc_qf_join(alo, ahi), zc_qf_join(blo, bhi), 1), lo, hi);
}
static inline void zc_qf_mul(uint64_t alo, uint64_t ahi, uint64_t blo, uint64_t bhi,
                             uint64_t *lo, uint64_t *hi) {
    zc_qf_split(zc_qf_mul_core(zc_qf_join(alo, ahi), zc_qf_join(blo, bhi)), lo, hi);
}
static inline void zc_qf_div(uint64_t alo, uint64_t ahi, uint64_t blo, uint64_t bhi,
                             uint64_t *lo, uint64_t *hi) {
    zc_qf_split(zc_qf_div_core(zc_qf_join(alo, ahi), zc_qf_join(blo, bhi)), lo, hi);
}
static inline double zc_qf_bits_to_double(uint64_t lo, uint64_t hi) {
    return zc_qf_to_double(zc_qf_join(lo, hi));
}
static inline float zc_qf_bits_to_float(uint64_t lo, uint64_t hi) {
    return zc_qf_to_float(zc_qf_join(lo, hi));
}
static inline int64_t zc_qf_bits_to_i64(uint64_t lo, uint64_t hi) {
    return zc_qf_to_i64(zc_qf_join(lo, hi));
}
static inline uint64_t zc_qf_bits_to_u64(uint64_t lo, uint64_t hi) {
    return zc_qf_to_u64(zc_qf_join(lo, hi));
}
static inline void zc_qf_from_u64_bits(uint64_t v, uint64_t *lo, uint64_t *hi) {
    zc_qf_split(zc_qf_from_u64(v), lo, hi);
}
static inline void zc_qf_from_i64_bits(int64_t v, uint64_t *lo, uint64_t *hi) {
    zc_qf_split(zc_qf_from_i64(v), lo, hi);
}

#endif /* ZERO_CC_QUAD_FOLD_H */
