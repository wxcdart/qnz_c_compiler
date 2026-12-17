/* Sprint 663: one load and signed conditional sum; full-width byte key. */
#include <limits.h>
#include <stdio.h>

__attribute__((noinline)) long reduce_scale2(const long *a, long n, long key) {
    long s = 0;
    for (long i = 0; i < n; i++) {
        if (a[i] > key) s += a[i] * 2;
    }
    return s;
}

__attribute__((noinline)) long reduce_volatile(const volatile long *a, long n, long key) {
    long s = 0;
    for (long i = 0; i < n; i++) {
        if (a[i] > key) s += a[i] * 2;
    }
    return s;
}

__attribute__((noinline)) int reduce_byte(const unsigned char *a, int n, int key) {
    int s = 0;
    for (int i = 0; i < n; i++) s += (a[i] == key);
    return s;
}

int main(void) {
    long a[] = {LONG_MIN, -2, 0, 1, 2, 3};
    long top[] = {LONG_MAX, 7};
    unsigned char b[] = {255, 0, 1, 255, 127, 128, 0};
    if (reduce_scale2(a, 6, -3) != 8 || reduce_scale2(a, 6, 1) != 10) return 1;
    if (reduce_scale2(top, 2, LONG_MAX) || reduce_scale2(NULL, 0, 0) ||
        reduce_scale2(NULL, LONG_MIN, 0) || reduce_volatile(a, 6, -3) != 8) return 2;
    if (reduce_byte(b, 7, 255) != 2 || reduce_byte(b, 7, 128) != 1 ||
        reduce_byte(b, 7, 0) != 2 || reduce_byte(b, 7, -1) ||
        reduce_byte(b, 7, 256) || reduce_byte(b, 7, INT_MAX) ||
        reduce_byte(NULL, INT_MIN, 255) || reduce_byte(NULL, 0, 0)) return 3;
    puts("scalar reductions ok");
    return 0;
}
