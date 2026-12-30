#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_MATH_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_MATH_H

/* Owns the virtual math.h payload (moved from virtual_headers.h in
 * Sprint 1446, with ISO C99 long double declarations for musl parity). */
static inline const char *zc_builtin_math_h(void) {
    return
        "#ifndef _MATH_H\n#define _MATH_H 1\n"
        "typedef float float_t;\ntypedef double double_t;\n"
        "#define M_PI 3.14159265358979323846\n"
        "#define M_E 2.7182818284590452354\n"
        "#define HUGE_VAL 1e309\n"
        "#define INFINITY (__builtin_inf())\n"
        "#define NAN (__builtin_nan(\"\"))\n"
        "#define FP_NAN 0\n#define FP_INFINITE 1\n#define FP_ZERO 2\n"
        "#define FP_SUBNORMAL 3\n#define FP_NORMAL 4\n"
        "#define fpclassify(x) __builtin_fpclassify(FP_NAN, FP_INFINITE, FP_NORMAL, FP_SUBNORMAL, FP_ZERO, (x))\n"
        /* The bit-level classifier preserves the type, evaluates x once,
         * and does not multiply infinity by zero. */
        "#define isfinite(x) __builtin_fpclassify(0, 0, 1, 1, 1, (x))\n"
        "#define isnormal(x) __builtin_isnormal((x))\n"
        "#define signbit(x) __builtin_signbit((x))\n"
        "double sin(double);\ndouble cos(double);\ndouble tan(double);\ndouble cosh(double);\ndouble sinh(double);\ndouble tanh(double);\ndouble asin(double);\ndouble acos(double);\ndouble atan(double);\n"
        "double atan2(double, double);\ndouble acosh(double);\ndouble asinh(double);\ndouble atanh(double);\ndouble pow(double, double);\n"
        "double exp(double);\ndouble exp2(double);\ndouble expm1(double);\ndouble erf(double);\ndouble erfc(double);\ndouble tgamma(double);\ndouble lgamma(double);\ndouble nan(const char *);\n"
        "double log(double);\ndouble log10(double);\ndouble log2(double);\ndouble log1p(double);\ndouble logb(double);\nint ilogb(double);\n"
        "double floor(double);\ndouble ceil(double);\ndouble round(double);\nlong lround(double);\nlong long llround(double);\n"
        "double fabs(double);\nfloat fabsf(float);\ndouble nearbyint(double);\ndouble rint(double);\ndouble trunc(double);\n"
        "double fmod(double, double);\ndouble remainder(double, double);\ndouble remquo(double, double, int *);\n"
        "double fdim(double, double);\ndouble fmin(double, double);\ndouble fmax(double, double);\ndouble nextafter(double, double);\n"
        "double cbrt(double);\ndouble sqrt(double);\ndouble hypot(double, double);\ndouble copysign(double, double);\n"
        "double frexp(double, int *);\ndouble ldexp(double, int);\ndouble scalbn(double, int);\ndouble scalbln(double, long);\n"
        "double modf(double, double *);\ndouble fma(double, double, double);\nlong lrint(double);\nlong long llrint(double);\nint isinf(double);\nint isnan(double);\n"
        "float sinf(float);\nfloat cosf(float);\nfloat tanf(float);\nfloat acosf(float);\nfloat coshf(float);\nfloat sinhf(float);\nfloat tanhf(float);\n"
        "float atan2f(float, float);\nfloat acoshf(float);\nfloat asinhf(float);\nfloat atanhf(float);\nfloat asinf(float);\nfloat atanf(float);\n"
        "float powf(float, float);\nfloat erff(float);\nfloat erfcf(float);\nfloat tgammaf(float);\nfloat lgammaf(float);\nfloat nanf(const char *);\n"
        "float expf(float);\nfloat exp2f(float);\nfloat expm1f(float);\nfloat scalbnf(float, int);\nfloat scalblnf(float, long);\n"
        "float logf(float);\nfloat log10f(float);\nfloat log2f(float);\nfloat log1pf(float);\nfloat logbf(float);\nint ilogbf(float);\n"
        "float floorf(float);\nfloat ceilf(float);\nfloat roundf(float);\nlong lroundf(float);\nlong long llroundf(float);\n"
        "float nearbyintf(float);\nfloat rintf(float);\nfloat truncf(float);\nfloat fmodf(float, float);\nfloat remainderf(float, float);\nfloat remquof(float, float, int *);\n"
        "float fdimf(float, float);\nfloat fminf(float, float);\nfloat fmaxf(float, float);\nfloat nextafterf(float, float);\n"
        "float cbrtf(float);\nfloat sqrtf(float);\nfloat hypotf(float, float);\nfloat copysignf(float, float);\nfloat frexpf(float, int *);\nfloat ldexpf(float, int);\nfloat modff(float, float *);\n"
        "float fmaf(float, float, float);\nlong lrintf(float);\nlong long llrintf(float);\nint isinff(float);\nint isnanf(float);\n"
        "long double sinl(long double);\nlong double cosl(long double);\nlong double tanl(long double);\nlong double asinl(long double);\nlong double acosl(long double);\nlong double atanl(long double);\n"
        "long double atan2l(long double, long double);\nlong double sinhl(long double);\nlong double coshl(long double);\nlong double tanhl(long double);\n"
        "long double asinhl(long double);\nlong double acoshl(long double);\nlong double atanhl(long double);\nlong double powl(long double, long double);\n"
        "long double expl(long double);\nlong double exp2l(long double);\nlong double expm1l(long double);\nlong double erfl(long double);\nlong double erfcl(long double);\n"
        "long double tgammal(long double);\nlong double lgammal(long double);\nlong double nanl(const char *);\n"
        "long double logl(long double);\nlong double log10l(long double);\nlong double log2l(long double);\nlong double log1pl(long double);\nlong double logbl(long double);\nint ilogbl(long double);\n"
        "long double floorl(long double);\nlong double ceill(long double);\nlong double roundl(long double);\nlong lroundl(long double);\nlong long llroundl(long double);\n"
        "long double fabsl(long double);\nlong double nearbyintl(long double);\nlong double rintl(long double);\nlong double truncl(long double);\n"
        "long double fmodl(long double, long double);\nlong double remainderl(long double, long double);\nlong double remquol(long double, long double, int *);\n"
        "long double fdiml(long double, long double);\nlong double fminl(long double, long double);\nlong double fmaxl(long double, long double);\n"
        "long double nextafterl(long double, long double);\nlong double nexttowardl(long double, long double);\ndouble nexttoward(double, long double);\nfloat nexttowardf(float, long double);\n"
        "long double cbrtl(long double);\nlong double sqrtl(long double);\nlong double hypotl(long double, long double);\nlong double copysignl(long double, long double);\n"
        "long double frexpl(long double, int *);\nlong double ldexpl(long double, int);\nlong double scalbnl(long double, int);\nlong double scalblnl(long double, long);\n"
        "long double modfl(long double, long double *);\nlong double fmal(long double, long double, long double);\nlong lrintl(long double);\nlong long llrintl(long double);\n"
        /* Match musl feature selection without exporting its feature macros. */
        "#if defined(_XOPEN_SOURCE) || defined(_GNU_SOURCE) || defined(_BSD_SOURCE) || defined(_DEFAULT_SOURCE) || defined(_ALL_SOURCE) || (!defined(_POSIX_SOURCE) && !defined(_POSIX_C_SOURCE) && !defined(__STRICT_ANSI__))\n"
        "double j0(double);\ndouble j1(double);\ndouble jn(int, double);\ndouble y0(double);\ndouble y1(double);\ndouble yn(int, double);\n"
        "#if !defined(_XOPEN_SOURCE) || defined(_GNU_SOURCE) || defined(_BSD_SOURCE) || defined(_DEFAULT_SOURCE) || defined(_ALL_SOURCE)\n"
        "float j0f(float);\nfloat j1f(float);\nfloat jnf(int, float);\nfloat y0f(float);\nfloat y1f(float);\nfloat ynf(int, float);\n"
        "double drem(double, double);\nfloat dremf(float, float);\n"
        "int finite(double);\nint finitef(float);\n"
        "double scalb(double, double);\nfloat scalbf(float, float);\n"
        "double significand(double);\nfloat significandf(float);\n"
        "double lgamma_r(double, int *);\nfloat lgammaf_r(float, int *);\n"
        "#endif\n"
        "#endif\n"
        "#endif\n";
}

#endif
