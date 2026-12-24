#include <float.h>
#include <stdint.h>
#include <string.h>

#if defined(__aarch64__)
_Static_assert(sizeof(long double) == 16, "AAPCS64 Linux long double is 16 bytes");
_Static_assert(_Alignof(long double) == 16, "AAPCS64 Linux long double is 16-byte aligned");
_Static_assert(__SIZEOF_LONG_DOUBLE__ == 16, "__SIZEOF_LONG_DOUBLE__ must be 16 on AArch64");
_Static_assert(__LDBL_MANT_DIG__ == 113, "__LDBL_MANT_DIG__ must be 113 on AArch64");
#if defined(__linux__)
_Static_assert(LDBL_MANT_DIG == __LDBL_MANT_DIG__ &&
               LDBL_MIN_EXP == -16381 && LDBL_MAX_EXP == 16384, "binary128 precision and range");
_Static_assert(LDBL_DIG == 33 && LDBL_DECIMAL_DIG == 36 && DECIMAL_DIG == 36,
               "binary128 decimal precision");
#endif
#elif defined(__x86_64__)
_Static_assert(sizeof(long double) == 16, "x86-64 long double is 16 bytes");
_Static_assert(__SIZEOF_LONG_DOUBLE__ == 16, "__SIZEOF_LONG_DOUBLE__ must be 16 on x86-64");
#endif

static long double g_ld = 1.0L + 0x1p-100L;

__attribute__((noinline))
static long double sum10_ld(long double a0, long double a1, long double a2, long double a3,
                            long double a4, long double a5, long double a6, long double a7,
                            long double s0, long double s1) {
    return a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7 + s0 + s1;
}

__attribute__((noinline))
static long double mixed_stack_ld(int i0, long double q0, long double q1, long double q2,
                                  long double q3, long double q4, long double q5,
                                  long double q6, long double q7, double d8,
                                  long double s_aligned) {
    return (long double)i0 + q0 + q1 + q2 + q3 + q4 + q5 + q6 + q7 + (long double)d8 + s_aligned;
}

int main(void) {
    long double a = 1.5L;
    long double b = 2.25L;
    long double c = a + b * 2.0L;
    if (c != 6.0L) return 1;

#if defined(__aarch64__)
    /* Bit-preserving >53-bit precision check: 1.0L + 2^-100 != 1.0L */
    long double eps = 0x1p-100L;
    long double one_plus = 1.0L + eps;
    if (one_plus == 1.0L) return 2;
    if (g_ld != one_plus) return 3;

    uint64_t bits[2];
    memcpy(bits, &one_plus, 16);
    if (bits[0] == 0 || bits[1] != 0x3fff000000000000ULL) return 4;
#if defined(__linux__)
    long double min = LDBL_TRUE_MIN;
    memcpy(bits, &min, sizeof(bits));
    if (bits[0] != 1 || bits[1] != 0 || LDBL_EPSILON != 0x1p-112L) return 8;
#endif
#endif

    long double s10 = sum10_ld(1.0L, 2.0L, 3.0L, 4.0L, 5.0L, 6.0L, 7.0L, 8.0L, 9.0L, 10.0L);
    if (s10 != 55.0L) return 5;

    long double sm = mixed_stack_ld(3, 1.0L, 2.0L, 3.0L, 4.0L, 5.0L, 6.0L, 7.0L, 8.0L, 0.5, 10.5L);
    if (sm != 50.0L) return 6;

    if (__builtin_sqrtl(9.0L) != 3.0L) return 7;
    return 0;
}
