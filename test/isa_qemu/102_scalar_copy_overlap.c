#include <limits.h>
#include <stdint.h>
#include <stdio.h>

__attribute__((noinline)) void scalar_copy_s(int *d, const int *s, int n, int k) {
    for (int i = 0; i < n; ++i) d[i] = s[i] * k + 1;
}

__attribute__((noinline)) void scalar_copy_u(uint32_t *d, const uint32_t *s, int n, uint32_t k) {
    for (int i = 0; i < n; i++) { d[i] = s[i] * k + 1u; }
}

__attribute__((noinline)) void scalar_copy_neighbor(int *d, const int *s, int n, int k) {
    for (int i = 0; i < n; ++i) d[i] = s[i + 1] * k + 1;
}

__attribute__((noinline)) void scalar_copy_volatile(int *d, const volatile int *s, int n, int k) {
    for (int i = 0; i < n; ++i) d[i] = s[i] * k + 1;
}

#if defined(__x86_64__) && !defined(_WIN32)
__attribute__((noinline, ms_abi)) void scalar_copy_ms(int *d, const int *s, int n, int k) {
    for (int i = 0; i < n; ++i) d[i] = s[i] * k + 1;
}
#endif

static int signed_case(int d, int s, int n, int k, int pattern) {
    int oracle[64], candidate[64];
    for (int i = 0; i < 64; ++i) oracle[i] = candidate[i] = i * 7 - 220 + pattern;
    for (int i = 0; i < n; ++i) {
        int64_t product = (int64_t)oracle[s + i] * k;
        if (product < INT_MIN || product >= INT_MAX) return 0;
        oracle[d + i] = (int)(product + 1);
    }
    scalar_copy_s(candidate + d, candidate + s, n, k);
    for (int i = 0; i < 64; ++i) if (candidate[i] != oracle[i]) return -1;
    return 1;
}

static int unsigned_case(int d, int s, int n, uint32_t k, uint32_t pattern) {
    uint32_t oracle[64], candidate[64];
    for (int i = 0; i < 64; ++i) {
        oracle[i] = candidate[i] = UINT32_MAX - (uint32_t)i * UINT32_C(5234129) - pattern;
    }
    for (int i = 0; i < n; ++i) {
        uint64_t product = (uint64_t)oracle[s + i] * k + 1;
        oracle[d + i] = (uint32_t)product;
    }
    scalar_copy_u(candidate + d, candidate + s, n, k);
    for (int i = 0; i < 64; ++i) if (candidate[i] != oracle[i]) return -1;
    return 1;
}

int main(void) {
    static const int sizes[] = {INT_MIN, -3, 0, 1, 2, 3, 7, 16, 22, 31};
    static const int factors[] = {INT_MIN, -7, -1, 0, 1, 3, INT_MAX};
    static const uint32_t salts[] = {0, 1, 2, 13, UINT32_MAX, UINT32_C(0x80000000), UINT32_C(0xf0021003)};
    int accepted = 0, wrapping = 0;
    scalar_copy_s(0, 0, INT_MIN, INT_MIN);
    scalar_copy_s(0, 0, 0, INT_MAX);
    scalar_copy_u(0, 0, -1, UINT32_MAX);
    scalar_copy_u(0, 0, 0, UINT32_MAX);
    for (unsigned ni = 0; ni < sizeof(sizes) / sizeof(sizes[0]); ++ni)
        for (unsigned ki = 0; ki < sizeof(factors) / sizeof(factors[0]); ++ki)
            for (int d = 4; d <= 28; d += 2)
                for (int s = 4; s <= 28; s += 2) {
                    int ok = signed_case(d, s, sizes[ni], factors[ki], d - s);
                    if (ok < 0 || unsigned_case(d, s, sizes[ni], salts[ki], (uint32_t)(d + s)) < 0) return 1;
                    accepted += ok;
                    ++wrapping;
                }
    int ends[] = {INT_MIN, INT_MAX - 1, 1, -1, 0};
    int got[5];
    scalar_copy_s(got, ends, 5, 1);
    if (got[0] != INT_MIN + 1 || got[1] != INT_MAX || got[2] != 2 || got[3] || got[4] != 1) return 2;
    scalar_copy_neighbor(got, ends, 2, 1);
    if (got[0] != INT_MAX || got[1] != 2) return 3;
    scalar_copy_volatile(got, ends, 2, 1);
    if (got[0] != INT_MIN + 1 || got[1] != INT_MAX) return 4;
#if defined(__x86_64__) && !defined(_WIN32)
    scalar_copy_ms(got, ends, 2, 1);
    if (got[0] != INT_MIN + 1 || got[1] != INT_MAX) return 5;
#endif
    printf("scalar copy: %d defined signed, %d unsigned whole buffers\n", accepted, wrapping);
    return 0;
}
