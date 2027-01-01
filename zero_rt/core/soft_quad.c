/* zero_rt/core/soft_quad.c
 *
 * IEEE-754 Quadruple-Precision (binary128, TFmode) Soft-Float Runtime
 * for ZeroCC targets without hardware binary128 FPU (riscv32, riscv64, aarch64).
 *
 * Representation: 128-bit unsigned integer (tf_t = unsigned __int128)
 *   bit 127     : sign
 *   bits 126..112: 15-bit biased exponent (bias = 16383)
 *   bits 111..0  : 112-bit significand (implicit leading 1 for normals)
 */

#include <stdint.h>

#if defined(ZC_AARCH64_MUSL_QUAD)
/* AArch64 musl passes IEEE binary128 in the platform long-double ABI. */
#if !defined(__aarch64__) || __LDBL_MANT_DIG__ != 113 || __LDBL_MAX_EXP__ != 16384
#error "AArch64 musl helpers require AAPCS64 binary128 long double"
#endif
#define __float128 long double
#endif

typedef unsigned __int128 tf_t;

#if defined(__riscv) && __riscv_xlen == 64
/* The musl LP64D ABI passes binary128 in integer register pairs because
 * it is wider than ABI_FLEN. Use the integer payload type at this ABI
 * boundary; the soft-quad core still interprets IEEE binary128 bits. */
#define __float128 tf_t
#endif

typedef union { double d; uint64_t u; } zc_sq_df_u;
/* ZeroCC models a float value as double, so any float in this file would call
 * the very conversions it defines.  ilp32 passes a float exactly like a
 * uint32_t, and everything here works on the bits. */
#if defined(__riscv_float_abi_soft)
#define float uint32_t
#endif
typedef union { float f; uint32_t u; } zc_sq_sf_u;

static inline uint64_t sq_d2u(double d) { zc_sq_df_u x; x.d = d; return x.u; }
static inline double sq_u2d(uint64_t u) { zc_sq_df_u x; x.u = u; return x.d; }
static inline uint32_t sq_f2u(float f) { zc_sq_sf_u x; x.f = f; return x.u; }
static inline float sq_u2f(uint32_t u) { zc_sq_sf_u x; x.u = u; return x.f; }

#define TF_EXP_BIAS  16383
#define TF_EXP_MASK  0x7FFFU
#define TF_SIGN_BIT  ((tf_t)1 << 127)
#define TF_FRAC_BITS 112
#define TF_FRAC_MASK (((tf_t)1 << 112) - 1)
#define TF_IMP_BIT   ((tf_t)1 << 112)
#define TF_QNAN      (((tf_t)0x7FFFU << 112) | ((tf_t)1 << 111))

#define TF_EMIN (-16382)
#define TF_EMAX 16383

/* Defined in the arithmetic section; the quad->float conversion
 * normalizes subnormal significands with it. */
static void tf_normalize(int32_t *e, tf_t *sig);

static inline int tf_is_nan(tf_t a) {
    uint32_t exp = (uint32_t)((a >> 112) & TF_EXP_MASK);
    tf_t frac = a & TF_FRAC_MASK;
    return (exp == TF_EXP_MASK) && (frac != 0);
}

static inline int tf_is_inf(tf_t a) {
    uint32_t exp = (uint32_t)((a >> 112) & TF_EXP_MASK);
    tf_t frac = a & TF_FRAC_MASK;
    return (exp == TF_EXP_MASK) && (frac == 0);
}

static inline int tf_is_zero(tf_t a) {
    return (a & ~TF_SIGN_BIT) == 0;
}

static inline tf_t tf_pack(uint32_t sign, uint32_t exp, tf_t frac) {
    return ((tf_t)(sign & 1) << 127) | ((tf_t)(exp & TF_EXP_MASK) << 112) | (frac & TF_FRAC_MASK);
}

#if defined(__riscv) && __riscv_xlen == 32
/* RV32 ILP32 ABI: 128-bit binary128 (> 2*XLEN) is passed by reference
 * (const tf_t *) and returned via hidden sret pointer (tf_t *out). */
#define SQ_RV32_REF 1
#endif

/* =========================================================================
 * Conversions: float/double <-> binary128
 * ========================================================================= */

static tf_t sq_extenddftf2(double a) {
    uint64_t u = sq_d2u(a);
    uint32_t sign = (uint32_t)(u >> 63);
    uint32_t exp = (uint32_t)((u >> 52) & 0x7FFU);
    uint64_t frac = u & 0x000FFFFFFFFFFFFFULL;

    if (exp == 0x7FFU) {
        if (frac != 0) {
            return tf_pack(sign, TF_EXP_MASK, ((tf_t)frac << 60) | ((tf_t)1 << 111));
        }
        return tf_pack(sign, TF_EXP_MASK, 0);
    }
    if (exp == 0) {
        if (frac == 0) return tf_pack(sign, 0, 0);
        int shift = 0;
        while ((frac & (1ULL << 52)) == 0) {
            frac <<= 1;
            shift++;
        }
        frac &= 0x000FFFFFFFFFFFFFULL;
        uint32_t tf_exp = (uint32_t)(TF_EXP_BIAS - 1022 - shift);
        return tf_pack(sign, tf_exp, (tf_t)frac << 60);
    }
    return tf_pack(sign, exp - 1023 + TF_EXP_BIAS, (tf_t)frac << 60);
}

static double sq_trunctfdf2(tf_t a) {
    uint32_t sign = (uint32_t)(a >> 127);
    int32_t exp = (int32_t)((a >> 112) & TF_EXP_MASK);
    tf_t frac = a & TF_FRAC_MASK;

    if (exp == (int32_t)TF_EXP_MASK) {
        if (frac != 0) {
            uint64_t df_frac = (uint64_t)(frac >> 60) | 0x0008000000000000ULL;
            return sq_u2d(((uint64_t)sign << 63) | (0x7FFULL << 52) | df_frac);
        }
        return sq_u2d(((uint64_t)sign << 63) | (0x7FFULL << 52));
    }
    if (exp == 0 && frac == 0) {
        return sq_u2d((uint64_t)sign << 63);
    }
    int32_t df_exp = exp - TF_EXP_BIAS + 1023;
    if (df_exp >= 0x7FF) {
        return sq_u2d(((uint64_t)sign << 63) | (0x7FFULL << 52));
    }
    if (df_exp <= 0) {
        /* Subnormal double (or zero): round the 113-bit significand
         * into the 52-bit subnormal field with RNE (the original code
         * truncated here). kept may reach 2^52, which is exactly the
         * min-normal encoding when OR-ed into the bit pattern. */
        tf_t sig = TF_IMP_BIT | frac;
        int shift = 60 + (1 - df_exp);
        if (shift > 114) return sq_u2d((uint64_t)sign << 63);
        uint64_t kept = (uint64_t)(sig >> shift);
        tf_t rem = sig & (((tf_t)1 << shift) - 1);
        tf_t half = (tf_t)1 << (shift - 1);
        if (rem > half || (rem == half && (kept & 1))) kept++;
        return sq_u2d(((uint64_t)sign << 63) | kept);
    }
    uint64_t df_frac = (uint64_t)(frac >> 60);
    uint64_t round_bit = (uint64_t)((frac >> 59) & 1);
    uint64_t sticky = ((frac & (((tf_t)1 << 59) - 1)) != 0) ? 1 : 0;
    if (round_bit && (sticky || (df_frac & 1))) {
        df_frac++;
        if (df_frac >= (1ULL << 52)) {
            df_frac = 0;
            df_exp++;
            if (df_exp >= 0x7FF) {
                return sq_u2d(((uint64_t)sign << 63) | (0x7FFULL << 52));
            }
        }
    }
    return sq_u2d(((uint64_t)sign << 63) | ((uint64_t)df_exp << 52) | df_frac);
}

static tf_t sq_extendsftf2(float a) {
#if defined(__riscv_float_abi_soft)
    extern double __extendsfdf2(float); /* a cast would convert the bits */
    return sq_extenddftf2(__extendsfdf2(a));
#else
    return sq_extenddftf2((double)a);
#endif
}

static float sq_trunctfsf2(tf_t a) {
    /* Direct 113 -> 24-bit rounding (the original went through
     * double, which double-rounds on values near a float midpoint). */
    uint32_t sign = (uint32_t)(a >> 127);
    uint32_t exp = (uint32_t)((a >> 112) & TF_EXP_MASK);
    tf_t frac = a & TF_FRAC_MASK;
    if (exp == TF_EXP_MASK) {
        if (frac) {
            uint32_t payload = (uint32_t)(frac >> 88);
            return sq_u2f(((uint64_t)sign << 31) | 0x7F800000U | 0x400000U | (payload & 0x3FFFFFU));
        }
        return sq_u2f(((uint64_t)sign << 31) | 0x7F800000U);
    }
    if (exp == 0 && frac == 0) return sq_u2f((uint64_t)sign << 31);
    int32_t e; tf_t sig;
    if (exp == 0) { e = TF_EMIN; sig = frac; }
    else { e = (int32_t)exp - TF_EXP_BIAS; sig = TF_IMP_BIT | frac; }
    tf_normalize(&e, &sig);
    int32_t fe = e + 127;
    /* Keep p significand bits: 24 for a normal float, fewer when the
     * result is subnormal (fe < 1), then round RNE at that width. */
    int drop = (fe >= 1) ? 89 : 89 + (1 - fe);
    if (drop > 114) return sq_u2f((uint64_t)sign << 31);
    uint32_t kept = (uint32_t)(sig >> drop);
    tf_t rem = sig & (((tf_t)1 << drop) - 1);
    tf_t half = (tf_t)1 << (drop - 1);
    if (rem > half || (rem == half && (kept & 1))) {
        kept++;
        if (fe >= 1 && kept >= (1U << 24)) { kept >>= 1; fe++; }
    }
    if (fe >= 255) return sq_u2f(((uint64_t)sign << 31) | 0x7F800000U);
    if (fe >= 1) return sq_u2f(((uint64_t)sign << 31) | ((uint32_t)fe << 23) | (kept & 0x7FFFFFU));
    /* Subnormal float: kept may have rounded up to 2^23 (min normal),
     * which the bit pattern encodes naturally. */
    return sq_u2f(((uint64_t)sign << 31) | kept);
}

/* =========================================================================
 * Unary & Comparisons
 * ========================================================================= */

#ifndef SQ_RV32_REF
/* libgcc-convention converters (see the export block at the bottom
 * of this file for why the by-value exports take __float128). */
static tf_t tf_from_q(__float128 q) { tf_t t; __builtin_memcpy(&t, &q, sizeof(t)); return t; }
static __float128 tf_to_q(tf_t t) { __float128 q; __builtin_memcpy(&q, &t, sizeof(q)); return q; }

__float128 __negtf2(__float128 a) {
    return tf_to_q(tf_from_q(a) ^ TF_SIGN_BIT);
}

long __unordtf2(__float128 a, __float128 b) {
    return tf_is_nan(tf_from_q(a)) || tf_is_nan(tf_from_q(b));
}
#endif

static int tf_cmp_core(tf_t a, tf_t b, int nan_ret) {
    if (tf_is_nan(a) || tf_is_nan(b)) return nan_ret;
    if (tf_is_zero(a) && tf_is_zero(b)) return 0;
    uint32_t sa = (uint32_t)(a >> 127);
    uint32_t sb = (uint32_t)(b >> 127);
    if (sa != sb) return sa ? -1 : 1;
    tf_t ua = a & ~TF_SIGN_BIT;
    tf_t ub = b & ~TF_SIGN_BIT;
    if (ua == ub) return 0;
    int lt = (ua < ub);
    return sa ? (lt ? 1 : -1) : (lt ? -1 : 1);
}

#ifndef SQ_RV32_REF
/* The compare exports return `long`, not `int`: GCC's caller-side
 * code for __float128 comparisons tests the sign of the FULL
 * return register (test %rax,%rax; js), so the -1/0/+1 result
 * must be sign-extended into the whole register — an int return
 * leaves the high half unspecified and breaks ordered compares.
 * libgcc's implementations satisfy this implicitly. */
long __eqtf2(__float128 a, __float128 b) { return tf_cmp_core(tf_from_q(a), tf_from_q(b), 1); }
long __netf2(__float128 a, __float128 b) { return tf_cmp_core(tf_from_q(a), tf_from_q(b), 1); }
long __lttf2(__float128 a, __float128 b) { return tf_cmp_core(tf_from_q(a), tf_from_q(b), 1); }
long __letf2(__float128 a, __float128 b) { return tf_cmp_core(tf_from_q(a), tf_from_q(b), 1); }
long __gttf2(__float128 a, __float128 b) { return tf_cmp_core(tf_from_q(a), tf_from_q(b), -1); }
long __getf2(__float128 a, __float128 b) { return tf_cmp_core(tf_from_q(a), tf_from_q(b), -1); }
#endif

/* =========================================================================
 * Integer <-> binary128 Conversions
 * ========================================================================= */

static tf_t sq_floatunsitf(uint32_t a) {
    if (a == 0) return 0;
    int msb = 31;
    while (msb > 0 && ((a >> msb) & 1U) == 0) msb--;
    tf_t frac = ((tf_t)a << (TF_FRAC_BITS - msb)) & TF_FRAC_MASK;
    return tf_pack(0, (uint32_t)(TF_EXP_BIAS + msb), frac);
}

static tf_t sq_floatsitf(int32_t a) {
    if (a == 0) return 0;
    uint32_t sign = (a < 0) ? 1U : 0U;
    uint32_t ua = (a < 0) ? (uint32_t)(-(int64_t)a) : (uint32_t)a;
    return sq_floatunsitf(ua) | ((tf_t)sign << 127);
}

static tf_t sq_floatunditf(uint64_t a) {
    if (a == 0) return 0;
    int msb = 63;
    while (msb > 0 && ((a >> msb) & 1ULL) == 0) msb--;
    tf_t frac = ((tf_t)a << (TF_FRAC_BITS - msb)) & TF_FRAC_MASK;
    return tf_pack(0, (uint32_t)(TF_EXP_BIAS + msb), frac);
}

static tf_t sq_floatditf(int64_t a) {
    if (a == 0) return 0;
    uint32_t sign = (a < 0) ? 1U : 0U;
    uint64_t ua = (a < 0) ? (0ULL - (uint64_t)a) : (uint64_t)a;
    return sq_floatunditf(ua) | ((tf_t)sign << 127);
}

static uint64_t sq_fixunstfdi(tf_t a) {
    uint32_t sign = (uint32_t)(a >> 127);
    int32_t exp = (int32_t)((a >> 112) & TF_EXP_MASK) - TF_EXP_BIAS;
    if (sign || exp < 0) return 0;
    if (exp >= 64) return ~0ULL;
    tf_t sig = TF_IMP_BIT | (a & TF_FRAC_MASK);
    return (uint64_t)(sig >> (TF_FRAC_BITS - exp));
}

static int64_t sq_fixtfdi(tf_t a) {
    uint32_t sign = (uint32_t)(a >> 127);
    int32_t exp = (int32_t)((a >> 112) & TF_EXP_MASK) - TF_EXP_BIAS;
    if (exp < 0) return 0;
    if (exp >= 63) return sign ? INT64_MIN : INT64_MAX;
    tf_t sig = TF_IMP_BIT | (a & TF_FRAC_MASK);
    uint64_t v = (uint64_t)(sig >> (TF_FRAC_BITS - exp));
    return sign ? -(int64_t)v : (int64_t)v;
}

static uint32_t sq_fixunstfsi(tf_t a) {
    uint64_t v = sq_fixunstfdi(a);
    return (v > UINT32_MAX) ? UINT32_MAX : (uint32_t)v;
}

static int32_t sq_fixtfsi(tf_t a) {
    int64_t v = sq_fixtfdi(a);
    if (v > INT32_MAX) return INT32_MAX;
    if (v < INT32_MIN) return INT32_MIN;
    return (int32_t)v;
}

/* =========================================================================
 * Arithmetic: add, sub, mul, div, sqrt - full binary128 precision.
 * (The original implementations were double fallbacks; replaced when
 * x86-64 adopted the real quad model - the s22 gcc-interop scenario
 * needs values that are not representable in double.)
 *
 * Unpacked form: value = sig * 2^(e - 112), sig a 113-bit unsigned
 * (implicit bit set for normals; subnormals use e = -16382 with
 * sig < 2^112). Working form W = sig << 3 (116 bits, value =
 * W * 2^(E - 115)) leaves the low 3 bits as round/guard/sticky room.
 * ========================================================================= */

/* Shift v right by n (0..127), OR-ing any shifted-out 1-bit into *sticky. */
static tf_t tf_shr_sticky(tf_t v, int n, int *sticky) {
    if (n <= 0) return v;
    if (n >= 128) { if (v) *sticky = 1; return 0; }
    if (v & (((tf_t)1 << n) - 1)) *sticky = 1;
    return v >> n;
}

/* Round a normalized working significand to 113 bits (RNE) and pack.
 * W has value = W * 2^(E - 115); sticky bits are already folded into
 * W's bit 0 by the caller. Handles overflow to Inf and gradual
 * underflow into the subnormal range. */
static tf_t tf_round_pack(uint32_t sign, int32_t E, tf_t W) {
    if (W == 0) return (tf_t)sign << 127;
    if (E < TF_EMIN) {
        int sticky = 0;
        W = tf_shr_sticky(W, TF_EMIN - E, &sticky);
        W |= (tf_t)(sticky != 0);
        E = TF_EMIN;
        if (W == 0) return (tf_t)sign << 127;
    }
    if (W >= ((tf_t)1 << 116)) {
        int sticky = (int)(W & 1);
        W = (W >> 1) | (tf_t)sticky;
        E++;
    }
    tf_t sig = W >> 3;
    tf_t rem = W & 7;
    if (rem > 4 || (rem == 4 && (sig & 1))) {
        sig++;
        if (sig >= ((tf_t)1 << 113)) { sig >>= 1; E++; }
    }
    if (E > TF_EMAX) return tf_pack(sign, TF_EXP_MASK, 0); /* Inf */
    if (sig >= TF_IMP_BIT) return tf_pack(sign, (uint32_t)(E + TF_EXP_BIAS), sig & TF_FRAC_MASK);
    return tf_pack(sign, 0, sig); /* subnormal (only reachable at E == TF_EMIN) */
}

/* Split a quad into sign / class / unpacked (e, sig). cls: 0 finite,
 * 1 zero, 2 inf, 3 nan. For finite nonzero, (e, sig) follow the
 * unpacked convention above. */
static void tf_unpack(tf_t a, uint32_t *sign, int *cls, int32_t *e, tf_t *sig) {
    *sign = (uint32_t)(a >> 127);
    uint32_t exp = (uint32_t)((a >> 112) & TF_EXP_MASK);
    tf_t frac = a & TF_FRAC_MASK;
    if (exp == TF_EXP_MASK) { *cls = frac ? 3 : 2; *e = 0; *sig = 0; return; }
    if (exp == 0 && frac == 0) { *cls = 1; *e = 0; *sig = 0; return; }
    *cls = 0;
    if (exp == 0) { *e = TF_EMIN; *sig = frac; }
    else { *e = (int32_t)exp - TF_EXP_BIAS; *sig = TF_IMP_BIT | frac; }
}

/* Normalize a nonzero finite (e, sig): shift subnormal significands
 * up to the 113-bit form, decrementing e to match. */
static void tf_normalize(int32_t *e, tf_t *sig) {
    if (*sig >= TF_IMP_BIT || *sig == 0) return;
    int shift = 0;
    tf_t s = *sig;
    while (s < TF_IMP_BIT) { s <<= 1; shift++; }
    *sig = s;
    *e -= shift;
}

static tf_t tf_addsub(tf_t a, tf_t b, int negate_b) {
    uint32_t sa, sb; int ca, cb; int32_t ea, eb; tf_t siga, sigb;
    tf_unpack(a, &sa, &ca, &ea, &siga);
    tf_unpack(b, &sb, &cb, &eb, &sigb);
    if (negate_b) sb ^= 1;
    if (ca == 3 || cb == 3) return TF_QNAN;
    if (ca == 2 || cb == 2) {
        if (ca == 2 && cb == 2 && sa != sb) return TF_QNAN;
        return tf_pack(ca == 2 ? sa : sb, TF_EXP_MASK, 0);
    }
    if (ca == 1 && cb == 1) return (tf_t)((sa == sb) ? sa : 0) << 127;
    if (ca == 1) return tf_pack(sb, (uint32_t)((b >> 112) & TF_EXP_MASK), b & TF_FRAC_MASK);
    if (cb == 1) return a;
    /* Order so (ea, Wa) >= (eb, Wb) lexicographically. */
    tf_t Wa = siga << 3, Wb = sigb << 3;
    if (ea < eb || (ea == eb && Wa < Wb)) {
        int32_t te = ea; ea = eb; eb = te;
        tf_t tw = Wa; Wa = Wb; Wb = tw;
        uint32_t ts = sa; sa = sb; sb = ts;
    }
    int sticky = 0;
    Wb = tf_shr_sticky(Wb, ea - eb, &sticky);
    Wb |= (tf_t)(sticky != 0);
    tf_t W;
    if (sa == sb) {
        W = Wa + Wb;
    } else {
        W = Wa - Wb;
        if (W == 0) return 0; /* exact cancellation -> +0 (RNE) */
        while (W < ((tf_t)1 << 115)) { W <<= 1; ea--; } /* W >= 1: <= 115 shifts */
    }
    return tf_round_pack(sa, ea, W);
}

static tf_t sq_addtf3(tf_t a, tf_t b) { return tf_addsub(a, b, 0); }
static tf_t sq_subtf3(tf_t a, tf_t b) { return tf_addsub(a, b, 1); }

/* Full 128x128 -> 256 product as four 64-bit limbs (little-endian). */
static void tf_mul256(tf_t a, tf_t b, uint64_t w[4]) {
    uint64_t a0 = (uint64_t)a, a1 = (uint64_t)(a >> 64);
    uint64_t b0 = (uint64_t)b, b1 = (uint64_t)(b >> 64);
    tf_t p00 = (tf_t)a0 * b0, p01 = (tf_t)a0 * b1;
    tf_t p10 = (tf_t)a1 * b0, p11 = (tf_t)a1 * b1;
    w[0] = (uint64_t)p00;
    tf_t t = (p00 >> 64) + (uint64_t)p01 + (uint64_t)p10;
    w[1] = (uint64_t)t;
    tf_t t2 = (t >> 64) + (p01 >> 64) + (p10 >> 64) + (uint64_t)p11;
    w[2] = (uint64_t)t2;
    w[3] = (uint64_t)((t2 >> 64) + (p11 >> 64));
}

static tf_t sq_multf3(tf_t a, tf_t b) {
    uint32_t sa, sb; int ca, cb; int32_t ea, eb; tf_t siga, sigb;
    tf_unpack(a, &sa, &ca, &ea, &siga);
    tf_unpack(b, &sb, &cb, &eb, &sigb);
    uint32_t sign = sa ^ sb;
    if (ca == 3 || cb == 3) return TF_QNAN;
    if ((ca == 2 && cb == 1) || (ca == 1 && cb == 2)) return TF_QNAN;
    if (ca == 2 || cb == 2) return tf_pack(sign, TF_EXP_MASK, 0);
    if (ca == 1 || cb == 1) return (tf_t)sign << 127;
    tf_normalize(&ea, &siga);
    tf_normalize(&eb, &sigb);
    uint64_t w[4];
    tf_mul256(siga, sigb, w);
    /* P = siga*sigb is 226 bits; W = P >> 109 (117 bits), sticky below. */
    tf_t W = ((tf_t)w[3] << 83) | ((tf_t)w[2] << 19) | (tf_t)(w[1] >> 45);
    int sticky = (w[0] != 0) || ((w[1] & ((1ULL << 45) - 1)) != 0);
    W |= (tf_t)(sticky != 0);
    return tf_round_pack(sign, ea + eb, W);
}

static tf_t sq_divtf3(tf_t a, tf_t b) {
    uint32_t sa, sb; int ca, cb; int32_t ea, eb; tf_t siga, sigb;
    tf_unpack(a, &sa, &ca, &ea, &siga);
    tf_unpack(b, &sb, &cb, &eb, &sigb);
    uint32_t sign = sa ^ sb;
    if (ca == 3 || cb == 3) return TF_QNAN;
    if ((ca == 2 && cb == 2) || (ca == 1 && cb == 1)) return TF_QNAN;
    if (ca == 2 || cb == 1) return tf_pack(sign, TF_EXP_MASK, 0);
    if (cb == 2 || ca == 1) return (tf_t)sign << 127;
    tf_normalize(&ea, &siga);
    tf_normalize(&eb, &sigb);
    /* Restoring division over the dividend bits (siga's 113 bits,
     * then k zero bits): Q = floor(siga * 2^k / sigb) must land in
     * [2^115, 2^116); siga/sigb in (0.5, 2) means k = 115 when
     * siga >= sigb, else k = 116 with the exponent adjusted. The
     * partial remainder stays < 2*sigb throughout, and a nonzero
     * final remainder folds into Q's sticky bit 0. */
    int k = (siga >= sigb) ? 115 : 116;
    tf_t r = 0, q = 0;
    for (int i = 112; i >= 0; i--) {
        r = (r << 1) | ((siga >> i) & 1); q <<= 1;
        if (r >= sigb) { r -= sigb; q |= 1; }
    }
    for (int i = 0; i < k; i++) {
        r <<= 1; q <<= 1;
        if (r >= sigb) { r -= sigb; q |= 1; }
    }
    if (r != 0) q |= 1;
    return tf_round_pack(sign, ea - eb - (k - 115), q);
}

/* floor(sqrt(n)) for n < 2^226, returned as a 113-bit integer, via
 * trial squares against the 256-bit product helper. */
static tf_t tf_isqrt(tf_t nhi, tf_t nlo) {
    tf_t root = 0;
    for (int k = 112; k >= 0; k--) {
        tf_t trial = root | ((tf_t)1 << k);
        uint64_t w[4];
        tf_mul256(trial, trial, w);
        tf_t sq_hi = ((tf_t)w[3] << 64) | (tf_t)w[2];
        tf_t sq_lo = ((tf_t)w[1] << 64) | (tf_t)w[0];
        if (sq_hi < nhi || (sq_hi == nhi && sq_lo <= nlo)) root = trial;
    }
    return root;
}

static tf_t sq_sqrttf2(tf_t a) {
    uint32_t sa; int ca; int32_t e; tf_t sig;
    tf_unpack(a, &sa, &ca, &e, &sig);
    if (ca == 3) return TF_QNAN;
    if (ca == 1) return a; /* sqrt(+-0) = +-0 */
    if (sa) return TF_QNAN; /* sqrt of a negative (incl. -Inf) */
    if (ca == 2) return a; /* sqrt(+Inf) */
    tf_normalize(&e, &sig);
    if (e & 1) { sig <<= 1; e--; } /* e even; sig now < 2^114 */
    /* sig' = round(sqrt(sig * 2^112)); result exponent e' = e/2 + 56. */
    tf_t nhi = sig >> 16;
    tf_t nlo = (sig & 0xFFFF) << 112;
    tf_t S = tf_isqrt(nhi, nlo);
    /* RNE: compare (2S+1)^2 against 4N = (nhi, nlo) << 2. */
    tf_t odd = 2 * S + 1;
    uint64_t w[4];
    tf_mul256(odd, odd, w);
    tf_t sq_hi = ((tf_t)w[3] << 64) | (tf_t)w[2];
    tf_t sq_lo = ((tf_t)w[1] << 64) | (tf_t)w[0];
    tf_t n4_hi = (nhi << 2) | (nlo >> 126);
    tf_t n4_lo = nlo << 2;
    int cmp = (n4_hi > sq_hi) ? 1 : (n4_hi < sq_hi) ? -1 :
              (n4_lo > sq_lo) ? 1 : (n4_lo < sq_lo) ? -1 : 0;
    if (cmp > 0 || (cmp == 0 && (S & 1))) S++;
    int32_t ep = e / 2; /* sig' already carries the 2^56 scaling via N = sig << 112 */
    if (S >= ((tf_t)1 << 113)) { S >>= 1; ep++; }
    return tf_pack(0, (uint32_t)(ep + TF_EXP_BIAS), S & TF_FRAC_MASK);
}

#ifdef SQ_RV32_REF
void __extenddftf2(tf_t *out, double a) { *out = sq_extenddftf2(a); }
double __trunctfdf2(const tf_t *a) { return sq_trunctfdf2(*a); }
void __extendsftf2(tf_t *out, float a) { *out = sq_extendsftf2(a); }
float __trunctfsf2(const tf_t *a) { return sq_trunctfsf2(*a); }
void __negtf2(tf_t *out, const tf_t *a) { *out = *a ^ TF_SIGN_BIT; }
int __unordtf2(const tf_t *a, const tf_t *b) { return tf_is_nan(*a) || tf_is_nan(*b); }
int __eqtf2(const tf_t *a, const tf_t *b) { return tf_cmp_core(*a, *b, 1); }
int __netf2(const tf_t *a, const tf_t *b) { return tf_cmp_core(*a, *b, 1); }
int __lttf2(const tf_t *a, const tf_t *b) { return tf_cmp_core(*a, *b, 1); }
int __letf2(const tf_t *a, const tf_t *b) { return tf_cmp_core(*a, *b, 1); }
int __gttf2(const tf_t *a, const tf_t *b) { return tf_cmp_core(*a, *b, -1); }
int __getf2(const tf_t *a, const tf_t *b) { return tf_cmp_core(*a, *b, -1); }
void __floatunsitf(tf_t *out, uint32_t a) { *out = sq_floatunsitf(a); }
void __floatsitf(tf_t *out, int32_t a) { *out = sq_floatsitf(a); }
void __floatunditf(tf_t *out, uint64_t a) { *out = sq_floatunditf(a); }
void __floatditf(tf_t *out, int64_t a) { *out = sq_floatditf(a); }
uint64_t __fixunstfdi(const tf_t *a) { return sq_fixunstfdi(*a); }
int64_t __fixtfdi(const tf_t *a) { return sq_fixtfdi(*a); }
uint32_t __fixunstfsi(const tf_t *a) { return sq_fixunstfsi(*a); }
int32_t __fixtfsi(const tf_t *a) { return sq_fixtfsi(*a); }
void __addtf3(tf_t *out, const tf_t *a, const tf_t *b) { *out = sq_addtf3(*a, *b); }
void __subtf3(tf_t *out, const tf_t *a, const tf_t *b) { *out = sq_subtf3(*a, *b); }
void __multf3(tf_t *out, const tf_t *a, const tf_t *b) { *out = sq_multf3(*a, *b); }
void __divtf3(tf_t *out, const tf_t *a, const tf_t *b) { *out = sq_divtf3(*a, *b); }
void __sqrttf2(tf_t *out, const tf_t *a) { *out = sq_sqrttf2(*a); }
#else
/* The x86-64 exports use the libgcc calling convention: __float128 values
 * travel in FP register pairs (x86-64 SysV: xmm0:xmm1), NOT as
 * integer-class __int128 pairs. The distinction is load-bearing:
 * these objects are linked into host-compiled binaries (the JIT
 * runtime object in zerocc itself and in test binaries embedding
 * the compiler), where a tf_t-signatured __addtf3 would shadow
 * libgcc's and receive its arguments in the wrong registers. The
 * sq_ cores keep the tf_t representation; the wrappers convert via
 * tf_from_q / tf_to_q (defined above the comparison exports). On RV64
 * the ABI type is tf_t itself so binary128 uses integer register pairs. */
__float128 __extenddftf2(double a) { return tf_to_q(sq_extenddftf2(a)); }
double __trunctfdf2(__float128 a) { return sq_trunctfdf2(tf_from_q(a)); }
__float128 __extendsftf2(float a) { return tf_to_q(sq_extendsftf2(a)); }
float __trunctfsf2(__float128 a) { return sq_trunctfsf2(tf_from_q(a)); }
__float128 __floatsitf(int32_t a) { return tf_to_q(sq_floatsitf(a)); }
__float128 __floatditf(int64_t a) { return tf_to_q(sq_floatditf(a)); }
__float128 __floatunsitf(uint32_t a) { return tf_to_q(sq_floatunsitf(a)); }
__float128 __floatunditf(uint64_t a) { return tf_to_q(sq_floatunditf(a)); }
int32_t __fixtfsi(__float128 a) { return sq_fixtfsi(tf_from_q(a)); }
int64_t __fixtfdi(__float128 a) { return sq_fixtfdi(tf_from_q(a)); }
uint32_t __fixunstfsi(__float128 a) { return sq_fixunstfsi(tf_from_q(a)); }
uint64_t __fixunstfdi(__float128 a) { return sq_fixunstfdi(tf_from_q(a)); }
__float128 __addtf3(__float128 a, __float128 b) { return tf_to_q(sq_addtf3(tf_from_q(a), tf_from_q(b))); }
__float128 __subtf3(__float128 a, __float128 b) { return tf_to_q(sq_subtf3(tf_from_q(a), tf_from_q(b))); }
__float128 __multf3(__float128 a, __float128 b) { return tf_to_q(sq_multf3(tf_from_q(a), tf_from_q(b))); }
__float128 __divtf3(__float128 a, __float128 b) { return tf_to_q(sq_divtf3(tf_from_q(a), tf_from_q(b))); }
__float128 __sqrttf2(__float128 a) { return tf_to_q(sq_sqrttf2(tf_from_q(a))); }
#endif
