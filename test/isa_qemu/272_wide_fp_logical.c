/* A floating value used as a truth value: zero and -0.0 are false, subnormals,
 * NaN and everything else are true. && and || compared float/double operands
 * with whatever sat first in .rodata (banner() keeps that non-zero), and
 * tested binary128 and decimal operands as addresses or bit patterns. */
#include <stdio.h>
__attribute__((noinline)) void banner(void) { printf("floating truth values\n"); }
#define DEF(T, s) \
    __attribute__((noinline)) _Bool rb_##s(T v) { return v; } \
    __attribute__((noinline)) int pb_##s(_Bool b) { return b; } \
    static void row_##s(const char *n, T x) { \
        volatile T m = x; T v = m; int k1 = 1, k0 = 0; \
        volatile int one = 1, none = 0; k1 = one; k0 = none; \
        int a = v && k1, b = k1 && v, c = v || k0, d = k0 || v, e = v && v, f = v || v; \
        int br = 0; if (v && 1) br += 1; if (1 && v) br += 2; if (v || 0) br += 4; if (0 || v) br += 8; \
        int w = 0; while (v && w < 1) w++; int g = 0; for (; g < 1 && v;) g++; \
        int h = 0; do h++; while (h < 2 && v); \
        _Bool i = v, j; j = v; _Bool l = (_Bool)v; \
        printf("%s %d%d%d%d%d%d br=%d loop=%d%d%d bool=%d%d%d%d%d not=%d%d t=%d if=%d\n", n, a, b, c, d, e, f, \
               br, w, g, h - 1, i, j, l, rb_##s(v), pb_##s(v), !v, !!v, v ? 1 : 0, ({ int q = 0; if (v) q = 1; q; })); \
    }
DEF(float, f)
DEF(double, d)
DEF(long double, l)
#define CX(T, s) \
    static void cx_##s(const char *n, T re, T im) { \
        volatile T r = re, i = im; _Complex T z = __builtin_complex((T)r, (T)i); \
        _Bool b = z; \
        printf("%s %d%d%d%d not=%d t=%d bool=%d\n", n, z && 1, 1 && z, z || 0, 0 || z, !z, z ? 1 : 0, b); \
    }
CX(float, f)
CX(double, d)
CX(long double, l)
int main(void) {
    banner();
    row_f("f0", 0.0f); row_f("f-0", -0.0f); row_f("f1", 1.0f); row_f("fsub", __FLT_DENORM_MIN__); row_f("fnan", __builtin_nanf(""));
    row_d("d0", 0.0); row_d("d-0", -0.0); row_d("d1", 1.0); row_d("dsub", __DBL_DENORM_MIN__); row_d("dnan", __builtin_nan(""));
    row_l("l0", 0.0L); row_l("l-0", -0.0L); row_l("l1", 1.0L); row_l("lsub", __LDBL_DENORM_MIN__); row_l("lnan", __builtin_nanl(""));
    row_l("linf", (long double)__builtin_inf());
    cx_f("cf00", 0, 0); cx_f("cf01", 0, 1); cx_f("cf-0", -0.0f, 0);
    cx_d("cd00", 0, 0); cx_d("cd01", 0, 1); cx_d("cd-0", -0.0, 0);
    cx_l("cl00", 0, 0); cx_l("cl01", 0, 1); cx_l("cl-0", -0.0L, 0);
#ifdef __x86_64__
    volatile __float128 q = 0, q1 = 1;
    printf("q %d%d%d%d %d%d\n", q && 1, q || 0, 1 && q, 0 || q, q1 && 1, 0 || q1);
#endif
    return 0;
}
