/* zero_rt's sqrt and fma against the host's correctly rounded instructions. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

double zc_sqrt(double);
float zc_sqrtf(float);
double zc_fma(double, double, double);
float zc_fmaf(float, float, float);

#ifndef N
#define N 20000000
#endif
static uint64_t state = 0x9E3779B97F4A7C15ULL;
static uint64_t rnd(void) { state ^= state << 13; state ^= state >> 7; state ^= state << 17; return state; }

/* Random bits, with exponents pulled toward the edges and toward each other. */
static uint64_t pick(void) {
    static const int edge[] = {0, 1, 2, 52, 53, 969, 1022, 1023, 1024, 1077, 2045, 2046, 2047};
    uint64_t u = rnd(), k = rnd() % 4;
    if (k == 0) return u;
    int e = k == 1 ? edge[rnd() % 13] : 1023 + (int)(rnd() % 121) - 60;
    u = (u & 0x800FFFFFFFFFFFFFULL) | ((uint64_t)e << 52);
    if (k == 3 && (rnd() & 1)) u &= ~((1ULL << (rnd() % 52)) - 1); /* short mantissas: ties */
    return u;
}
static double d(uint64_t u) { double v; memcpy(&v, &u, 8); return v; }
static float f(uint32_t u) { float v; memcpy(&v, &u, 4); return v; }
static uint32_t pickf(void) {
    uint32_t u = (uint32_t)rnd(), k = rnd() % 3;
    if (k != 0) {
    int e = k == 1 ? (int)(rnd() % 3) * 127 + (int)(rnd() % 2) : 127 + (int)(rnd() % 61) - 30;
    u = (u & 0x807FFFFFu) | ((uint32_t)e << 23);
    if (rnd() & 1) u &= ~((1u << (rnd() % 23)) - 1);
    }
#ifdef QUIET_FLOAT_NAN
    /* ZeroCC on RISC-V turns a signaling float parameter into infinity. */
    if ((u & 0x7FFFFFFFu) > 0x7F800000u) u |= 0x00400000u;
#endif
    return u;
}
static int same(double a, double b) { return (a != a && b != b) || !memcmp(&a, &b, 8); }
static int samef(float a, float b) { return (a != a && b != b) || !memcmp(&a, &b, 4); }

int main(void) {
    long bad[4] = {0}, n = N;
    for (long i = 0; i < n; i++) {
        double x = d(pick()), y = d(pick()), z = d(pick());
        /* z near -x*y exercises cancellation. */
        if (i % 4 == 0) { volatile double p = x * y; z = -p; }
        volatile double s = __builtin_sqrt(x), m = __builtin_fma(x, y, z);
        if (!same(zc_sqrt(x), s) && bad[0]++ < 3) printf("sqrt %a: %a want %a\n", x, zc_sqrt(x), s);
        if (!same(zc_fma(x, y, z), m) && bad[1]++ < 3) printf("fma %a %a %a: %a want %a\n", x, y, z, zc_fma(x, y, z), m);
        float a = f(pickf()), b = f(pickf()), c = f(pickf());
        if (i % 4 == 0) { volatile float p = a * b; c = -p; }
        volatile float sf = __builtin_sqrtf(a), mf = __builtin_fmaf(a, b, c);
        if (!samef(zc_sqrtf(a), sf) && bad[2]++ < 3) printf("sqrtf %a: %a want %a\n", a, zc_sqrtf(a), sf);
        if (!samef(zc_fmaf(a, b, c), mf) && bad[3]++ < 3) printf("fmaf %a %a %a: %a want %a\n", a, b, c, zc_fmaf(a, b, c), mf);
    }
    printf("soft_math_check: %ld inputs each, wrong: sqrt %ld fma %ld sqrtf %ld fmaf %ld\n", n, bad[0], bad[1], bad[2], bad[3]);
    return (bad[0] | bad[1] | bad[2] | bad[3]) != 0;
}
