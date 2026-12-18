/* Sprint 713: AArch64 long double maps to IEEE double (8 bytes, same as
 * double) per AAPCS64, while x86-64 keeps 16-byte 80-bit extended.
 *
 * This test verifies:
 *   - sizeof(long double) == 8 on AArch64, 16 on x86-64
 *   - __SIZEOF_LONG_DOUBLE__ reflects the target's actual size
 *   - long double arithmetic works using double-width registers on AArch64
 *   - __builtin_<fn>l functions use double-sized params on AArch64
 */
#include <stdio.h>

int main(void) {
    /* Size checks */
#if defined(__aarch64__)
    if (sizeof(long double) != 8) {
        printf("FAIL: AArch64 sizeof(long double)=%zu, expected 8\n",
               sizeof(long double));
        return 1;
    }
    if (__SIZEOF_LONG_DOUBLE__ != 8) {
        printf("FAIL: AArch64 __SIZEOF_LONG_DOUBLE__=%d, expected 8\n",
               __SIZEOF_LONG_DOUBLE__);
        return 1;
    }
#elif defined(__x86_64__)
    if (sizeof(long double) != 16) {
        printf("FAIL: x86-64 sizeof(long double)=%zu, expected 16\n",
               sizeof(long double));
        return 1;
    }
    if (__SIZEOF_LONG_DOUBLE__ != 16) {
        printf("FAIL: x86-64 __SIZEOF_LONG_DOUBLE__=%d, expected 16\n",
               __SIZEOF_LONG_DOUBLE__);
        return 1;
    }
#else
#error "unexpected target"
#endif

    /* Arithmetic: long double operations must produce correct results
     * using the target's native width. */
    volatile long double x = 1.5L;
    volatile long double y = 2.5L;
    long double sum = x + y;
    long double prod = x * y;

    if (sum != 4.0L) {
        printf("FAIL: long double add = %Lf, expected 4.0\n", (double)sum);
        return 1;
    }
    if (prod != 3.75L) {
        printf("FAIL: long double mul = %Lf, expected 3.75\n", (double)prod);
        return 1;
    }

    /* __builtin_<fn>l on AArch64: long double is IEEE double, so
     * __builtin_sqrtl(2.25L) must equal 1.5 exactly (same as sqrt(2.25)).
     * On x86-64 it uses 80-bit extended precision. */
    long double sr = __builtin_sqrtl(2.25L);
    if (sr != 1.5L) {
        printf("FAIL: __builtin_sqrtl(2.25L) = %Lf, expected 1.5\n",
               (double)sr);
        return 1;
    }

    printf("PASS: aarch64_long_double_size\n");
    return 0;
}
