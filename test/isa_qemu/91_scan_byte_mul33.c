/* Sprint 664: reuse one signed byte and compute x*33 in the register ring. */
#include <limits.h>
#include <stdio.h>

__attribute__((noinline)) unsigned long scan_mix(const signed char *s, int n, int sep) {
    unsigned long hash = 5381, words = 0;
    int in_word = 0;
    for (int i = 0; i < n; ++i) {
        signed char ch = s[i];
        hash = hash * 33 + ch;
        if (ch == sep) in_word = 0;
        else if (!in_word) {
            in_word = 1;
            ++words;
        }
    }
    return words * 1000003 + hash;
}

__attribute__((noinline)) long scale_signed(long x) { return 33 * x; }
__attribute__((noinline)) unsigned long scale_unsigned(unsigned long x) { return x * 33UL; }
__attribute__((noinline)) unsigned long scale_other(unsigned long x) { return x * 35UL; }
__attribute__((noinline)) int scale_narrow(int x) { return x * 33; }

int main(void) {
    signed char s[] = {-128, -2, 0, -2, 127, -128, 7};
    volatile long n = -123;
    volatile unsigned long u = ULONG_MAX;
    volatile int m = -81;
    unsigned long h = 5381;
    for (int i = 0; i < 7; ++i) h = (h << 5) + h + (unsigned long)(long)s[i];
    if (scan_mix(s, 7, -2) != h + 3000009 || scan_mix(s, 7, 254) != h + 1000003 ||
        scan_mix(s, 7, -128) != h + 2000006 || scan_mix(NULL, 0, INT_MAX) != 5381 ||
        scan_mix(NULL, INT_MIN, INT_MIN) != 5381) return 1;
    if (scale_signed(n) != -4059 || scale_unsigned(u) != ULONG_MAX - 32 ||
        scale_other(u) != ULONG_MAX - 34 || scale_narrow(m) != -2673) return 2;
    puts("scalar scan ok");
    return 0;
}
