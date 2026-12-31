/*
 * opt_vec_fp_strict.c - Sprint 1490 (Joint 14) regression.
 *
 * Without an explicit fast-math flag, standard -O0..-O3 must preserve
 * strict IEEE-754 floating-point reduction associativity and signed-zero
 * semantics (-0.0f + -0.0f == -0.0f, sequential evaluation order).
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static uint32_t bitsf(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static uint64_t bitsd(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }

__attribute__((noinline)) static float sumf_zero(const float *a, int n) {
    float s = 0.0f;
    for (int i = 0; i < n; i++) s += a[i];
    return s;
}

__attribute__((noinline)) static float sumf_negzero(const float *a, int n) {
    float s = -0.0f;
    for (int i = 0; i < n; i++) s += a[i];
    return s;
}

__attribute__((noinline)) static double sumd_zero(const double *a, int n) {
    double s = 0.0;
    for (int i = 0; i < n; i++) s += a[i];
    return s;
}

__attribute__((noinline)) static double sumd_negzero(const double *a, int n) {
    double s = -0.0;
    for (int i = 0; i < n; i++) s += a[i];
    return s;
}

__attribute__((noinline)) static int sumi(const int *a, int n) {
    int s = 0;
    for (int i = 0; i < n; i++) s += a[i];
    return s;
}

int main(void) {
    float af[32], nzf[16];
    double ad[32], nzd[16];
    int ai[32];
    for (int i = 0; i < 32; i++) {
        af[i] = (i == 0) ? 1e8f : (i == 1) ? -1e8f : 1.0f;
        ad[i] = (i == 0) ? 1e16 : (i == 1) ? -1e16 : 1.0;
        ai[i] = i + 1;
    }
    for (int i = 0; i < 16; i++) {
        nzf[i] = -0.0f;
        nzd[i] = -0.0;
    }

    int failures = 0;
    if (bitsf(sumf_zero(af, 32)) != 0x41f00000u) {
        printf("FAIL sumf_zero: got %08x want 41f00000\n", bitsf(sumf_zero(af, 32)));
        failures++;
    }
    if (bitsf(sumf_negzero(nzf, 16)) != 0x80000000u) {
        printf("FAIL sumf_negzero: got %08x want 80000000\n", bitsf(sumf_negzero(nzf, 16)));
        failures++;
    }
    if (bitsd(sumd_zero(ad, 32)) != 0x403e000000000000ULL) {
        printf("FAIL sumd_zero: got %016llx\n", (unsigned long long)bitsd(sumd_zero(ad, 32)));
        failures++;
    }
    if (bitsd(sumd_negzero(nzd, 16)) != 0x8000000000000000ULL) {
        printf("FAIL sumd_negzero: got %016llx\n", (unsigned long long)bitsd(sumd_negzero(nzd, 16)));
        failures++;
    }
    if (sumi(ai, 32) != 528) {
        printf("FAIL sumi: got %d want 528\n", sumi(ai, 32));
        failures++;
    }
    if (failures == 0) printf("PASS\n");
    return failures ? 1 : 0;
}
