/* Sprint 638: at -O2/-O3 the x86-64 allocator prefers the proven-dead
 * first operand's register for a scalar double multiply (OP_FMUL), so
 * the two-address mulsd's leading movsd elides. Shapes that must stay
 * correct under the hint and its fallbacks:
 *  - the eligible shape `sum += a[i] * b[i]` (the product's first
 *    operand dies at the multiply);
 *  - a first operand still live after the multiply (no hint);
 *  - a loop-carried first operand `r = r * s[i] + c` (the
 *    backedge-extended live end rejects the hint);
 *  - register pressure with many live doubles around the multiply
 *    (the hint is a preference; allocation still decides);
 *  - a loaded value used twice or live after the multiply (no
 *    isolation; the copy stays and results stay correct);
 *  - single-precision multiply (computes double-width, then rounds);
 *  - signed zero, NaN and overflow through the multiply.
 * Self-checking; prints ok=1 on success. Expected values from host
 * gcc -O2 (identical at -O0: no reassociation is involved). */
#include <stdio.h>

__attribute__((noinline)) double dot(const double *a, const double *b, int n) {
    double sum = 0.0;
    for (int i = 0; i < n; i++) sum += a[i] * b[i];
    return sum;
}

__attribute__((noinline)) double live_src(double x, double y, double z) {
    double p = x * y;
    return p + x * z;
}

__attribute__((noinline)) double loopcarried(double r, const double *s, int n) {
    for (int i = 0; i < n; i++) r = r * s[i] + 0.5;
    return r;
}

__attribute__((noinline)) double pressure(const double *v, int n) {
    double a = v[0], b = v[1], c = v[2], d = v[3], e = v[4], f = v[5], g = v[6], h = v[7];
    double acc = 0.0;
    for (int i = 8; i < n; i++) {
        double t = v[i] * a;
        acc += t;
        a += 0.125; b += 0.25; c += 0.375; d += 0.5;
        e += 0.625; f += 0.75; g += 0.875; h += 1.0;
    }
    return acc + a + b + c + d + e + f + g + h;
}

/* Right-associated volatile reads keep the outer operands live when the
 * innermost multiply is lowered, exceeding the x86-64 XMM pool. */
__attribute__((noinline)) double spill_product(const volatile double *v) {
    return v[0] + (v[1] + (v[2] + (v[3] + (v[4] + (v[5] +
           (v[6] + (v[7] + (v[8] + (v[9] + (v[10] + (v[11] +
           (v[12] + (v[13] + v[14] * v[15])))))))))))));
}

__attribute__((noinline)) double load_used_twice(const double *v, int n) {
    double s = 0.0;
    for (int i = 0; i < n; i++) { double x = v[i]; s += x * x; }
    return s;
}

__attribute__((noinline)) double load_live_after(const double *v, int n) {
    double s = 0.0, last = 0.0;
    for (int i = 0; i < n; i++) { double x = v[i]; s += x * 2.0; last = x; }
    return s + last;
}

__attribute__((noinline)) float fmul32(float a, float b) {
    return a * b;
}

__attribute__((noinline)) double mul2(double x, double y) {
    return x * y;
}

static int is_nan(double x) {
    union { double d; unsigned long long u; } t;
    t.d = x;
    return (t.u & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL &&
           (t.u & 0x000fffffffffffffULL) != 0;
}

int main(void) {
    int ok = 1;
    const double a[] = {1.5, -2.25, 3.125, 4.5, -5.75, 6.875, 7.0, 8.5};
    const double b[] = {0.5, 4.0, -1.25, 2.75, 3.5, -0.125, 1.0, 2.0};
    const double v[] = {1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0,
                        0.5, 1.5, 2.5, 3.5, 4.5, 5.5, 6.5, 7.5};
    union { double d; unsigned long long u; } t;
    union { float f; unsigned int u; } f32;

    if (dot(a, b, 8) != 0x1.9ep+1) { printf("dot=%a\n", dot(a, b, 8)); ok = 0; }
    if (live_src(3.0, 7.0, 11.0) != 0x1.bp+5) { printf("live_src=%a\n", live_src(3.0, 7.0, 11.0)); ok = 0; }
    if (loopcarried(1.25, b, 8) != 0x1.f8cp+3) { printf("loopcarried=%a\n", loopcarried(1.25, b, 8)); ok = 0; }
    if (pressure(v, 16) != 0x1.edp+6) { printf("pressure=%a\n", pressure(v, 16)); ok = 0; }

    if (load_used_twice(a, 8) != 0x1.dddp+7) { printf("used_twice=%a\n", load_used_twice(a, 8)); ok = 0; }
    if (load_live_after(a, 8) != 0x1.bcp+5) { printf("live_after=%a\n", load_live_after(a, 8)); ok = 0; }

    if (spill_product(v) != 102.75) { printf("spill_product=%a\n", spill_product(v)); ok = 0; }

    f32.f = fmul32(1.0000001f, 3.1415925f);
    if (f32.u != 0x40490fdcU) { printf("fmul32=%08x\n", f32.u); ok = 0; }

    t.d = mul2(-0.0, 2.0);
    if (t.u != 0x8000000000000000ULL) { printf("mz=%016llx\n", t.u); ok = 0; }
    t.d = mul2(-0.0, -1.0);
    if (t.u != 0x0000000000000000ULL) { printf("pz=%016llx\n", t.u); ok = 0; }
    {
        union { unsigned long long u; double d; } nan;
        nan.u = 0x7ff8000000000000ULL;
        if (!is_nan(mul2(nan.d, 3.0))) { printf("nan lost\n"); ok = 0; }
        if (!is_nan(mul2(2.5, nan.d))) { printf("nan2 lost\n"); ok = 0; }
    }
    t.d = mul2(1.0e300, 1.0e300);
    if (t.u != 0x7ff0000000000000ULL) { printf("inf=%016llx\n", t.u); ok = 0; }

    printf("ok=%d\n", ok);
    return ok ? 0 : 1;
}
