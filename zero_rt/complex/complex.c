/* zero_rt/complex/complex.c - ZeroCC runtime helper for complex division.
 *
 * MIT License.
 *
 * Background:
 *   ZeroCC's IR lowering delegates `_Complex double` division (and
 *   `_Complex long double` where sizeof(long double) == 8) to `__divdc3`.
 *   In the static-musl build, the executable has no dynamic linker to dlopen
 *   libgcc_s.so.1 at runtime. This host module provides `__divdc3` directly
 *   inside the ZeroCC executable so that JIT dlsym(RTLD_DEFAULT, "__divdc3")
 *   resolves it from the process's own symbol table.
 *
 * Mathematical Algorithm:
 *   - Scaled complex division based on Smith's algorithm (CACM 1962, Alg 116).
 *   - Overflow avoidance: inputs are scaled by 0.5 when denominator magnitude
 *     approaches DBL_MAX.
 *   - Subnormal precision protection: intermediate values are scaled by
 *     1.0 / DBL_EPSILON when denominator magnitude is in subnormal range,
 *     preventing precision loss from coarse subnormal spacing.
 *   - Alternate algebraic ordering is selected when the denominator ratio is
 *     subnormal to avoid premature underflow.
 *   - Special-value handling conforms to ISO C99 Annex G.5.1 for infinity
 *     and NaN recovery.
 */

#include <float.h>

#include "ext80_complex.h"

static inline double _zrt_fabs(double x) {
    return __builtin_fabs(x);
}

static inline double _zrt_copysign(double mag, double sgn) {
    return __builtin_copysign(mag, sgn);
}

double _Complex __divdc3(double a, double b, double c, double d) {
    const double max_limit = DBL_MAX * 0.5;
    const double min_normal = DBL_MIN;
    const double eps = DBL_EPSILON;
    const double scale_up = 1.0 / DBL_EPSILON;
    const double safe_max = max_limit * eps;

    double abs_c = _zrt_fabs(c);
    double abs_d = _zrt_fabs(d);
    double real_part, imag_part;

    if (abs_c < abs_d) {
        if (abs_d >= max_limit) {
            a *= 0.5;
            b *= 0.5;
            c *= 0.5;
            d *= 0.5;
        }
        if (abs_d < eps) {
            a *= scale_up;
            b *= scale_up;
            c *= scale_up;
            d *= scale_up;
        } else {
            double abs_a = _zrt_fabs(a);
            double abs_b = _zrt_fabs(b);
            if (((abs_a < min_normal) && (abs_b < safe_max) && (abs_d < safe_max)) ||
                ((abs_b < min_normal) && (abs_a < safe_max) && (abs_d < safe_max))) {
                a *= scale_up;
                b *= scale_up;
                c *= scale_up;
                d *= scale_up;
            }
        }
        double ratio = c / d;
        double denom = c * ratio + d;
        if (_zrt_fabs(ratio) > min_normal) {
            real_part = (a * ratio + b) / denom;
            imag_part = (b * ratio - a) / denom;
        } else {
            real_part = (c * (a / d) + b) / denom;
            imag_part = (c * (b / d) - a) / denom;
        }
    } else {
        if (abs_c >= max_limit) {
            a *= 0.5;
            b *= 0.5;
            c *= 0.5;
            d *= 0.5;
        }
        if (abs_c < eps) {
            a *= scale_up;
            b *= scale_up;
            c *= scale_up;
            d *= scale_up;
        } else {
            double abs_a = _zrt_fabs(a);
            double abs_b = _zrt_fabs(b);
            if (((abs_a < min_normal) && (abs_b < safe_max) && (abs_c < safe_max)) ||
                ((abs_b < min_normal) && (abs_a < safe_max) && (abs_c < safe_max))) {
                a *= scale_up;
                b *= scale_up;
                c *= scale_up;
                d *= scale_up;
            }
        }
        double ratio = d / c;
        double denom = d * ratio + c;
        if (_zrt_fabs(ratio) > min_normal) {
            real_part = (b * ratio + a) / denom;
            imag_part = (b - a * ratio) / denom;
        } else {
            real_part = (a + d * (b / c)) / denom;
            imag_part = (b - d * (a / c)) / denom;
        }
    }

    /* ISO C99 Annex G.5.1 NaN / Inf exceptional recovery */
    if (__builtin_isnan(real_part) && __builtin_isnan(imag_part)) {
        if (c == 0.0 && d == 0.0 && (!__builtin_isnan(a) || !__builtin_isnan(b))) {
            real_part = _zrt_copysign(__builtin_huge_val(), c) * a;
            imag_part = _zrt_copysign(__builtin_huge_val(), c) * b;
        } else if ((__builtin_isinf(a) || __builtin_isinf(b)) &&
                   __builtin_isfinite(c) && __builtin_isfinite(d)) {
            double inf_a = _zrt_copysign(__builtin_isinf(a) ? 1.0 : 0.0, a);
            double inf_b = _zrt_copysign(__builtin_isinf(b) ? 1.0 : 0.0, b);
            real_part = __builtin_huge_val() * (inf_a * c + inf_b * d);
            imag_part = __builtin_huge_val() * (inf_b * c - inf_a * d);
        } else if ((__builtin_isinf(c) || __builtin_isinf(d)) &&
                   __builtin_isfinite(a) && __builtin_isfinite(b)) {
            double inf_c = _zrt_copysign(__builtin_isinf(c) ? 1.0 : 0.0, c);
            double inf_d = _zrt_copysign(__builtin_isinf(d) ? 1.0 : 0.0, d);
            real_part = 0.0 * (a * inf_c + b * inf_d);
            imag_part = 0.0 * (b * inf_c - a * inf_d);
        }
    }

    double _Complex quotient;
    __real__ quotient = real_part;
    __imag__ quotient = imag_part;
    return quotient;
}

/* zero_rt/complex/complex.c — additional libgcc replacements.
 *
 * __muldc3, __mulsc3, __mulxc3: complex multiply for _Complex double,
 * _Complex float, and _Complex long double respectively.
 * __popcountdi2: population count of a 64-bit integer.
 *
 * These are called by zerocc's own host-built objects and by musl libc.a
 * when linking statically. Providing them here removes the host libgcc
 * dependency from the build and link lines.
 *
 * Complex multiplication follows ISO C99 Annex G.5.1 special-value rules:
 *   - NaN * (not Inf)  -> NaN
 *   - (not Inf) * NaN  -> NaN
 *   - Inf * 0          -> NaN
 *   - Inf * finite     -> Inf
 *   - Inf * Inf        -> Inf
 */

float _Complex __mulsc3(float a, float b, float c, float d) {
    float real = a * c - b * d;
    float imag = a * d + b * c;

    int a_inf = __builtin_isinf(a) || __builtin_isinf(b);
    int b_inf = __builtin_isinf(c) || __builtin_isinf(d);
    int a_zero = (a == 0.0f && b == 0.0f);
    int b_zero = (c == 0.0f && d == 0.0f);
    int a_nan = __builtin_isnan(a) || __builtin_isnan(b);
    int b_nan = __builtin_isnan(c) || __builtin_isnan(d);

    if ((a_nan && !b_inf) || (b_nan && !a_inf) ||
        (a_inf && b_zero) || (b_inf && a_zero)) {
        real = __builtin_nanf("");
        imag = __builtin_nanf("");
    }

    float _Complex result;
    __real__ result = real;
    __imag__ result = imag;
    return result;
}

double _Complex __muldc3(double a, double b, double c, double d) {
    double real = a * c - b * d;
    double imag = a * d + b * c;

    int a_inf = __builtin_isinf(a) || __builtin_isinf(b);
    int b_inf = __builtin_isinf(c) || __builtin_isinf(d);
    int a_zero = (a == 0.0 && b == 0.0);
    int b_zero = (c == 0.0 && d == 0.0);
    int a_nan = __builtin_isnan(a) || __builtin_isnan(b);
    int b_nan = __builtin_isnan(c) || __builtin_isnan(d);

    if ((a_nan && !b_inf) || (b_nan && !a_inf) ||
        (a_inf && b_zero) || (b_inf && a_zero)) {
        real = __builtin_nan("");
        imag = __builtin_nan("");
    }

    double _Complex result;
    __real__ result = real;
    __imag__ result = imag;
    return result;
}

long double _Complex __mulxc3(long double a, long double b,
                              long double c, long double d) {
    long double real = a * c - b * d;
    long double imag = a * d + b * c;

    int a_inf = __builtin_isinfl(a) || __builtin_isinfl(b);
    int b_inf = __builtin_isinfl(c) || __builtin_isinfl(d);
    int a_zero = (a == 0.0L && b == 0.0L);
    int b_zero = (c == 0.0L && d == 0.0L);
    int a_nan = __builtin_isnanl(a) || __builtin_isnanl(b);
    int b_nan = __builtin_isnanl(c) || __builtin_isnanl(d);

    if ((a_nan && !b_inf) || (b_nan && !a_inf) ||
        (a_inf && b_zero) || (b_inf && a_zero)) {
        real = __builtin_nanl("");
        imag = __builtin_nanl("");
    }

    long double _Complex result;
    __real__ result = real;
    __imag__ result = imag;
    return result;
}

int __popcountdi2(long long a) {
    unsigned long long x = (unsigned long long)a;
    x -= (x >> 1) & 0x5555555555555555ULL;
    x = (x & 0x3333333333333333ULL) + ((x >> 2) & 0x3333333333333333ULL);
    x = (x + (x >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
    x += x >> 8;
    x += x >> 16;
    x += x >> 32;
    return (int)(x & 0x7F);
}

/* Sprint 574: hashed spinlock pool for _Atomic _Complex compound
 * assignment where no whole-object hardware CAS exists (_Complex
 * long double everywhere, _Complex double on RISC-V64). Same shape
 * as libatomic's lock pool: the lock is chosen by address hash, so
 * unrelated objects rarely contend and every compound update of one
 * object serializes. Acquire is seq_cst-strength (exchange-acquire /
 * store-release). Not reentrant: a compound update must not recurse
 * into another compound update of an object hashing to the same
 * lock from within the critical section -- the lowering never calls
 * user code between acquire and release. */
static int __zc_atomic_locks[64];

static int *__zc_atomic_lock_for(const void *p) {
    unsigned long h = (unsigned long)p;
    h = (h >> 4) ^ (h >> 10);
    return &__zc_atomic_locks[h & 63ul];
}

void __zc_atomic_lock_acquire(const void *p) {
    int *lock = __zc_atomic_lock_for(p);
    while (__atomic_exchange_n(lock, 1, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(lock, __ATOMIC_RELAXED)) {
        }
    }
}

void __zc_atomic_lock_release(const void *p) {
    __atomic_store_n(__zc_atomic_lock_for(p), 0, __ATOMIC_RELEASE);
}

#if defined(__x86_64__) && !defined(_WIN32)
/* 0: uninitialized, 1: software lock, 2: CX16, 3: aligned AVX move.
 * The AVX load is both atomic and non-writing, unlike CMPXCHG16B.
 * Preserve explicit ordering even on the AVX path, where the move alone
 * does not provide the full ordering of the locked alternative. */
static int zc_atomic128_class;

static __attribute__((noinline)) unsigned zc_atomic128_xstate(void) {
    unsigned xstate;
    __asm__ volatile ("xgetbv" : "=a"(xstate) : "c"(0) : "edx");
    return xstate;
}

static int zc_atomic128_choose(void) {
    unsigned leaf, features, unused;
    __asm__ volatile ("cpuid" : "=a"(leaf), "=c"(features), "=d"(unused) : "a"(1) : "ebx");
    (void)leaf;
    (void)unused;
    if (!(features & (1u << 13))) return 1;
    if ((features & (3u << 27)) == (3u << 27) &&
        (zc_atomic128_xstate() & 6u) == 6u) return 3;
    return 2;
}

/* XMM0 is caller-saved, and these helpers have no C FP or vector values.
 * ZeroCC's inline asm clobber model only accepts integer registers. */
#ifdef __ZEROCC__
#define ZC_AVX_CLOBBERS "memory"
#else
#define ZC_AVX_CLOBBERS "xmm0", "memory"
#endif

static __attribute__((noinline)) void zc_atomic128_avx_load(void *obj, void *value) {
    __asm__ volatile ("mfence\n\tvmovdqa (%0), %%xmm0\n\tvmovdqu %%xmm0, (%1)"
                      : : "r"(obj), "r"(value) : ZC_AVX_CLOBBERS);
}

static __attribute__((noinline)) void zc_atomic128_avx_store(void *obj, void *value) {
    __asm__ volatile ("vmovdqu (%0), %%xmm0\n\tvmovdqa %%xmm0, (%1)\n\tmfence"
                      : : "r"(value), "r"(obj) : ZC_AVX_CLOBBERS);
}

/* Return false when the caller must use the compiler's CX16 path. The
 * object has 16-byte alignment; the C builtin's result buffer need not. */
int __zc_atomic128_try_avx_or_lock(void *obj, void *value, int store) {
    int family = __atomic_load_n(&zc_atomic128_class, __ATOMIC_RELAXED);
    if (!family) {
        family = zc_atomic128_choose();
        __atomic_store_n(&zc_atomic128_class, family, __ATOMIC_RELAXED);
    }
    if (family == 2) return 0;
    if (family == 3) {
        if (store) zc_atomic128_avx_store(obj, value);
        else zc_atomic128_avx_load(obj, value);
        return 1;
    }
    /* Hardware without CX16 uses the ZeroCC lock pool, as other targets
     * already do for wide complex atomics without a hardware primitive. */
    __zc_atomic_lock_acquire(obj);
    unsigned char *dst = store ? obj : value;
    const unsigned char *src = store ? value : obj;
    for (unsigned i = 0; i < 16; ++i) dst[i] = src[i];
    __zc_atomic_lock_release(obj);
    return 1;
}
#undef ZC_AVX_CLOBBERS
#endif
