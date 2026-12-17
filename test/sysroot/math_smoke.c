/* Bundled musl math smoke (Sprint 652).
 *
 * Math-only consumer fixture for the shipped no-GCC artifacts: the
 * x86-64 native tarball's bundled sysroot and the separate AArch64
 * sysroot companion.  It is compiled by the installed zerocc with an
 * empty PATH and linked by ZeroCC's own linker against musl libc.a
 * (libm.a is an empty compatibility archive); the GNU cross-link
 * interop gate is separate and proves nothing about this path.
 *
 * Inputs come from volatile globals so calls reach the library instead
 * of folding at compile time.  Checks use identities and tolerances,
 * not bit-exact transcendentals, so x86-64 (80-bit long double) and
 * AArch64 (binary128 long double) both pass.  Output is one line:
 * "math-smoke: all ok (<n> checks)".
 */
#include <errno.h>
#include <fenv.h>
#include <math.h>
#include <stdio.h>

static volatile double vx = 0.75;
static volatile double vy = 1.25;
static volatile float vfx = 0.75f;
static volatile long double vlx = 0.75L;
static int checks;
static int failures;

static void expect(int ok, const char *what) {
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL %s\n", what);
    }
}

static void near(double got, double want, double tol, const char *what) {
    expect(fabs(got - want) <= tol, what);
}

int main(void) {
    double x = vx, y = vy;
    float fx = vfx;
    long double lx = vlx;
    int e = 0;
    double frac, whole;

    /* Roots, powers, exponentials, logarithms. */
    near(sqrt(x * x), x, 1e-12, "sqrt");
    near(cbrt(27.0 * x / x), 3.0, 1e-12, "cbrt");
    near(hypot(3.0 * x / x, 4.0), 5.0, 1e-12, "hypot");
    near(pow(y, 2.0), y * y, 1e-12, "pow");
    near(exp(log(y)), y, 1e-12, "exp/log");
    near(exp2(log2(y)), y, 1e-12, "exp2/log2");
    near(log10(100.0 * y / y), 2.0, 1e-12, "log10");
    near(expm1(log1p(x)), x, 1e-12, "expm1/log1p");

    /* Trigonometry and hyperbolics. */
    near(sin(x) * sin(x) + cos(x) * cos(x), 1.0, 1e-12, "sin/cos");
    near(tan(x), sin(x) / cos(x), 1e-12, "tan");
    near(asin(sin(x)), x, 1e-12, "asin");
    near(acos(cos(x)), x, 1e-12, "acos");
    near(atan(tan(x)), x, 1e-12, "atan");
    near(atan2(y, x), atan(y / x), 1e-12, "atan2");
    near(cosh(x) * cosh(x) - sinh(x) * sinh(x), 1.0, 1e-12, "sinh/cosh");
    near(tanh(x), sinh(x) / cosh(x), 1e-12, "tanh");
    near(asinh(sinh(x)), x, 1e-12, "asinh");
    near(acosh(cosh(y)), y, 1e-12, "acosh");
    near(atanh(tanh(x)), x, 1e-12, "atanh");

    /* Special functions. */
    near(erf(0.0 * x), 0.0, 1e-12, "erf");
    near(erfc(0.0 * x), 1.0, 1e-12, "erfc");
    near(tgamma(5.0 * x / x), 24.0, 1e-9, "tgamma");
    near(lgamma(5.0 * x / x), log(24.0), 1e-12, "lgamma");
    near(j0(0.0 * x), 1.0, 1e-12, "j0");
    near(y0(y), 0.25821685159454083, 1e-12, "y0");

    /* Rounding and remainder. */
    near(floor(y), 1.0, 0.0, "floor");
    near(ceil(y), 2.0, 0.0, "ceil");
    near(trunc(-y), -1.0, 0.0, "trunc");
    near(round(y), 1.0, 0.0, "round");
    near(rint(y), 1.0, 0.0, "rint");
    near(nearbyint(y), 1.0, 0.0, "nearbyint");
    near(fabs(-x), x, 0.0, "fabs");
    near(fmod(y, x), 0.5, 1e-12, "fmod");
    near(remainder(y, x), -0.25, 1e-12, "remainder");
    near(copysign(x, -y), -x, 0.0, "copysign");
    near(nextafter(x, y) - x, 1.1102230246251565e-16, 1e-30, "nextafter");
    near(scalbn(x, 3), 8.0 * x, 0.0, "scalbn");
    near(ldexp(x, 3), 8.0 * x, 0.0, "ldexp");
    frac = frexp(y, &e);
    expect(frac == 0.625 && e == 1, "frexp");
    frac = modf(y, &whole);
    expect(frac == 0.25 && whole == 1.0, "modf");
    near(fma(x, y, x), x * y + x, 1e-12, "fma");
    near(fmax(x, y), y, 0.0, "fmax");
    near(fmin(x, y), x, 0.0, "fmin");
    near(fdim(y, x), 0.5, 1e-12, "fdim");

    /* Classification and error reporting. */
    expect(isnan(NAN) && !isnan(x), "isnan");
    expect(isinf(INFINITY) && !isinf(x), "isinf");
    expect(isfinite(x) && !isfinite(INFINITY), "isfinite");
    expect(signbit(-x) && !signbit(x), "signbit");
    expect(fpclassify(x) == FP_NORMAL && fpclassify(0.0 * x) == FP_ZERO,
           "fpclassify");
    /* musl math_errhandling is MATH_ERREXCEPT only: domain errors raise
     * FE_INVALID (checked below), errno is not required to change. */
    expect(isnan(sqrt(-x)), "sqrt domain NaN");
    expect(EDOM == 33, "EDOM from sysroot errno.h");
    feclearexcept(FE_ALL_EXCEPT);
    (void)sqrt(-x);
    expect(fetestexcept(FE_INVALID) != 0, "fenv invalid");

    /* Float family. */
    expect(fabsf(sqrtf(fx * fx) - fx) < 1e-6f, "sqrtf");
    expect(fabsf(sinf(fx) * sinf(fx) + cosf(fx) * cosf(fx) - 1.0f) < 1e-6f,
           "sinf/cosf");
    expect(fabsf(expf(logf(fx + 1.0f)) - (fx + 1.0f)) < 1e-6f, "expf/logf");
    expect(floorf(fx + 1.0f) == 1.0f && ceilf(fx) == 1.0f, "floorf/ceilf");
    expect(fabsf(powf(fx, 2.0f) - fx * fx) < 1e-6f, "powf");
    expect(fabsf(fmodf(1.25f, fx) - 0.5f) < 1e-6f, "fmodf");

#if defined(__x86_64__)
    /* Long double family: x86-64 converts the double model to/from the
     * SysV 80-bit external ABI.  On AArch64 the internal model is still
     * double-width while musl expects binary128, so external long-double
     * libm calls are a recorded exclusion in the coverage matrix, not
     * silently exercised here. */
    expect(fabsl(sqrtl(lx * lx) - lx) < 1e-12L, "sqrtl");
    expect(fabsl(sinl(lx) * sinl(lx) + cosl(lx) * cosl(lx) - 1.0L) < 1e-12L,
           "sinl/cosl");
    expect(fabsl(expl(logl(lx + 1.0L)) - (lx + 1.0L)) < 1e-12L, "expl/logl");
    expect(floorl(lx + 1.0L) == 1.0L && ceill(lx) == 1.0L, "floorl/ceill");
    expect(fabsl(powl(lx, 2.0L) - lx * lx) < 1e-12L, "powl");
    expect(fabsl(fmodl(1.25L, lx) - 0.5L) < 1e-12L, "fmodl");
#endif

    if (failures) {
        printf("math-smoke: %d/%d FAILED\n", failures, checks);
        return 1;
    }
    printf("math-smoke: all ok (%d checks)\n", checks);
    return 0;
}
