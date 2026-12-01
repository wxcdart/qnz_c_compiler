/* 1- and 2-byte strided vector lane moves (pinsrb/pinsrw/pextrb/pextrw): nested
 * loops with a non-unit row stride are outer-loop vectorized at -O3. Results are
 * checked against a scalar model so neighbouring elements must stay intact. */
#include <stdio.h>

#define DEF(NAME, T, R, C, OP) \
__attribute__((noinline)) static void NAME(T *c, const T *a, const T *b) { \
    for (int i = 0; i < R; i++) \
        for (int j = 0; j < C; j++) \
            c[i * C + j] = (T)(a[i * C + j] OP b[i * C + j]); \
}
DEF(add_s3, short, 8, 3, +)
DEF(sub_s5, short, 16, 5, -)
DEF(xor_s2, short, 12, 2, ^)
DEF(add_c3, signed char, 16, 3, +)
DEF(sub_c5, signed char, 20, 5, -)
DEF(xor_c7, unsigned char, 9, 7, ^)

static int fails;
#define RUN(NAME, T, N, OP) do { \
    T a[N], b[N], c[N], w[N]; \
    for (int k = 0; k < N; k++) { a[k] = (T)(k * 7 + 3); b[k] = (T)(k * 13 - 50); c[k] = (T)0x55; w[k] = (T)(a[k] OP b[k]); } \
    NAME(c, a, b); \
    for (int k = 0; k < N; k++) if (c[k] != w[k]) { printf("FAIL %s[%d] = %d, want %d\n", #NAME, k, (int)c[k], (int)w[k]); fails++; break; } \
} while (0)

int main(void) {
    RUN(add_s3, short, 24, +);
    RUN(sub_s5, short, 80, -);
    RUN(xor_s2, short, 24, ^);
    RUN(add_c3, signed char, 48, +);
    RUN(sub_c5, signed char, 100, -);
    RUN(xor_c7, unsigned char, 63, ^);
    printf(fails ? "strided small: %d FAIL\n" : "strided small ok\n", fails);
    return fails != 0;
}
