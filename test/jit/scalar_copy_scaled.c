/* Sprint 650: preserve the scalar loop's alias and zero-trip behavior. */
#include <limits.h>
#include <stdio.h>

__attribute__((noinline)) static void scale(int *d, const int *s, int n, int k) {
    for (int i = 0; i < n; ++i) d[i] = s[i] * k + 1;
}

__attribute__((noinline)) static void ref(volatile int *d, const volatile int *s, int n, int k) {
    for (int i = 0; i < n; ++i) d[i] = s[i] * k + 1;
}

/* Runtime bounds exercise the same dynamic loop as the overlap cases. */
static volatile int zero_count, negative_count = INT_MIN;

int main(void) {
    static const int cases[][4] = {{0, 1, 23, -2}, {1, 0, 23, -2}, {0, 27, 19, 7},
                                  {3, 3, 21, 5}, {7, 4, 12, 0}, {2, 4, 1, -3}};
    scale(0, 0, zero_count, 7);
    scale(0, 0, negative_count, 7);
    int ok = 1;
    for (unsigned c = 0; c < sizeof cases / sizeof *cases; ++c) {
        int a[64], b[64];
        for (int i = 0; i < 64; ++i) a[i] = b[i] = (i % 11) - 5;
        scale(a + cases[c][0], a + cases[c][1], cases[c][2], cases[c][3]);
        ref(b + cases[c][0], b + cases[c][1], cases[c][2], cases[c][3]);
        for (int i = 0; i < 64; ++i) if (a[i] != b[i]) ok = 0;
    }
    printf("ok=%d\n", ok);
    return !ok;
}
