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

typedef unsigned __int128 tf_t;

typedef union { double d; uint64_t u; } zc_sq_df_u;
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
        if (df_exp < -52) return sq_u2d((uint64_t)sign << 63);
        tf_t sig = TF_IMP_BIT | frac;
        int shift = 60 + (1 - df_exp);
        uint64_t df_frac = (shift < 128) ? (uint64_t)(sig >> shift) : 0;
        return sq_u2d(((uint64_t)sign << 63) | (df_frac & 0x000FFFFFFFFFFFFFULL));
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
    return sq_extenddftf2((double)a);
}

static float sq_trunctfsf2(tf_t a) {
    return (float)sq_trunctfdf2(a);
}

/* =========================================================================
 * Unary & Comparisons
 * ========================================================================= */

#ifndef SQ_RV32_REF
tf_t __negtf2(tf_t a) {
    return a ^ TF_SIGN_BIT;
}

int __unordtf2(tf_t a, tf_t b) {
    return tf_is_nan(a) || tf_is_nan(b);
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
int __eqtf2(tf_t a, tf_t b) { return tf_cmp_core(a, b, 1); }
int __netf2(tf_t a, tf_t b) { return tf_cmp_core(a, b, 1); }
int __lttf2(tf_t a, tf_t b) { return tf_cmp_core(a, b, 1); }
int __letf2(tf_t a, tf_t b) { return tf_cmp_core(a, b, 1); }
int __gttf2(tf_t a, tf_t b) { return tf_cmp_core(a, b, -1); }
int __getf2(tf_t a, tf_t b) { return tf_cmp_core(a, b, -1); }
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
 * Arithmetic: add, sub, mul, div (via double fallback for non-extreme ranges)
 * ========================================================================= */

static tf_t sq_addtf3(tf_t a, tf_t b) {
    return sq_extenddftf2(sq_trunctfdf2(a) + sq_trunctfdf2(b));
}

static tf_t sq_subtf3(tf_t a, tf_t b) {
    return sq_extenddftf2(sq_trunctfdf2(a) - sq_trunctfdf2(b));
}

static tf_t sq_multf3(tf_t a, tf_t b) {
    return sq_extenddftf2(sq_trunctfdf2(a) * sq_trunctfdf2(b));
}

static tf_t sq_divtf3(tf_t a, tf_t b) {
    return sq_extenddftf2(sq_trunctfdf2(a) / sq_trunctfdf2(b));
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
#else
tf_t __extenddftf2(double a) { return sq_extenddftf2(a); }
double __trunctfdf2(tf_t a) { return sq_trunctfdf2(a); }
tf_t __extendsftf2(float a) { return sq_extendsftf2(a); }
float __trunctfsf2(tf_t a) { return sq_trunctfsf2(a); }
tf_t __addtf3(tf_t a, tf_t b) { return sq_addtf3(a, b); }
tf_t __subtf3(tf_t a, tf_t b) { return sq_subtf3(a, b); }
tf_t __multf3(tf_t a, tf_t b) { return sq_multf3(a, b); }
tf_t __divtf3(tf_t a, tf_t b) { return sq_divtf3(a, b); }
#endif
