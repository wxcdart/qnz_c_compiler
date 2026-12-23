#include <stdarg.h>
#include <stdio.h>

static long vsum_helper(int n, va_list ap) {
    long s = 0;
    for (int i = 0; i < n; i++) s += va_arg(ap, long);
    return s;
}

static long var_mix(int tag, ...) {
    (void)tag;
    va_list ap, ap2;
    va_start(ap, tag);
    va_copy(ap2, ap);
    long s = vsum_helper(8, ap);
    for (int i = 0; i < 8; i++) (void)va_arg(ap2, long);
    unsigned long ul = va_arg(ap2, unsigned long);
    double d = va_arg(ap2, double);
    va_end(ap2);
    va_end(ap);
    return s + (long)ul + (long)d;
}

int main(void) {
    if (sizeof(1L) != sizeof(long)) return 1;
    if (sizeof(1UL) != sizeof(unsigned long)) return 2;
    if (sizeof(1LL) != sizeof(long long)) return 3;
    if (sizeof(1ULL) != 8) return 4;
    if (sizeof(10LL) != 8) return 5;

    long r = var_mix(1, 1L, 2L, 3L, 4L, 5L, 6L, 7L, 8L, 10UL, 20.0);
    if (r != 66L) {
        printf("FAIL r=%ld\n", r);
        return 6;
    }
    return 0;
}
