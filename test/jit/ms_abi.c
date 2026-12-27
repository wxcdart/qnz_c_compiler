
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>

#if defined(__GNUC__) && !defined(__ZEROCC__)
typedef __builtin_ms_va_list zc_va_list;
#define zc_va_start(ap, last) __builtin_ms_va_start(ap, last)
#define zc_va_arg(ap, type)   __builtin_va_arg(ap, type)
#define zc_va_end(ap)         __builtin_ms_va_end(ap)
#else
typedef va_list zc_va_list;
#define zc_va_start(ap, last) va_start(ap, last)
#define zc_va_arg(ap, type)   va_arg(ap, type)
#define zc_va_end(ap)         va_end(ap)
#endif

#define MS_ABI __attribute__((ms_abi))

/* Test 1: 4 integer arguments (RCX, RDX, R8, R9) */
MS_ABI int add4(int a, int b, int c, int d) {
    return a + b * 2 + c * 3 + d * 4;
}

/* Test 2: FP arguments in XMM0..XMM3 */
MS_ABI double addfp(double a, double b, double c, double d) {
    return a + b * 2.0 + c * 3.0 + d * 4.0;
}

/* Test 3: Interleaved int and fp in unified slots 0..3 */
MS_ABI double interleave(int a, double b, int c, double d) {
    return (double)a + b + (double)c + d;
}

/* Test 4: Stack arguments (slots 4+) */
MS_ABI int add8(int a, int b, int c, int d, int e, int f, int g, int h) {
    return a + b + c + d + e + f + g + h;
}

/* Test 5: Structs */
typedef struct {
    int x;
    int y;
} SmallStruct; /* 8 bytes -> returns in RAX */

typedef struct {
    int a, b, c;
} MediumStruct; /* 12 bytes -> uses sret */

MS_ABI SmallStruct make_small(int x, int y) {
    SmallStruct s;
    s.x = x;
    s.y = y;
    return s;
}

MS_ABI MediumStruct make_medium(int a, int b, int c) {
    MediumStruct m;
    m.a = a;
    m.b = b;
    m.c = c;
    return m;
}

MS_ABI int take_medium(MediumStruct m) {
    return m.a + m.b + m.c;
}

/* Test 6: Variadic */
MS_ABI int ms_sum(int count, ...) {
    zc_va_list ap;
    zc_va_start(ap, count);
    int total = 0;
    for (int i = 0; i < count; i++) {
        total += zc_va_arg(ap, int);
    }
    zc_va_end(ap);
    return total;
}

/* Test 7: Callee-saved rsi/rdi preservation check */
MS_ABI int clobber_caller_regs(int x) {
    /* Touch rsi and rdi inside ms_abi function */
    __asm__ __volatile__("movq $0x11223344, %%rsi; movq $0x55667788, %%rdi" ::: "rsi", "rdi");
    return x * 2;
}

/* Sprint 1329: a small record taken straight from a call result. */
#define ZC_REC(N) typedef struct { char a[N]; } Rec##N; \
    static Rec##N make_rec##N(void) { Rec##N v; for (int i = 0; i < N; i++) v.a[i] = (char)(i + 1); return v; } \
    MS_ABI static int take_rec##N(Rec##N x, int w) { int s = 0; for (int i = 0; i < N; i++) s += x.a[i] * (i + 1); return s * 100 + w; }
ZC_REC(1) ZC_REC(2) ZC_REC(3) ZC_REC(4) ZC_REC(5) ZC_REC(7) ZC_REC(8) ZC_REC(12) ZC_REC(16)
#define ZC_CHECK(N, S) do { Rec##N (*p)(void) = make_rec##N; Rec##N l; int z = 1; \
    if (take_rec##N(make_rec##N(), 7) != (S) * 100 + 7 || take_rec##N(p(), 7) != (S) * 100 + 7 || \
        take_rec##N((z++, make_rec##N()), 7) != (S) * 100 + 7 || take_rec##N(l = make_rec##N(), 7) != (S) * 100 + 7) { \
        printf("Test 9 failed at size %d\n", N); return 11; } } while (0)

/* Sprint 1331: an inline ms_abi function pointer parameter keeps its
 * convention, and does not change the convention of the outer function. */
static int sysv_takes(int (MS_ABI *g)(int, int), int k) { return g(7, 3) + k * 1000; }
MS_ABI static int ms_takes(int (MS_ABI *g)(int, int)) { return g(7, 3); }
static int proto_takes(int (MS_ABI *)(int, int), int);
static int proto_takes(int (MS_ABI *const g)(int, int), int k) { return g(k, 3); }
MS_ABI static int tens(int a, int b) { return a * 10 + b; }

/* Sprint 1333: 8-byte vectors and _Complex int travel in the slot by value. */
typedef int __attribute__((vector_size(8))) V2i1333;
MS_ABI static int take_v2(V2i1333 v, int w) { return v[0] * 1000 + v[1] * 100 + w; }
MS_ABI static int take_ci(_Complex int v, int w) { return __real__ v * 1000 + __imag__ v * 100 + w; }

/* Sprint 1334: 16-byte values arrive by reference. */
typedef float __attribute__((vector_size(16))) V4f1334;
MS_ABI static int take_v4(V4f1334 v, int w) { return (int)(v[0] * 1000 + v[3] * 100) + w; }
MS_ABI static int take_cd(_Complex double v, int w) { return (int)(__real__ v * 1000 + __imag__ v * 100) + w; }
#ifdef __SIZEOF_INT128__
MS_ABI static int take_i128(__int128 v, int w) { return (int)v * 1000 + (int)(v >> 64) * 100 + w; }
#endif

/* Sprint 1335: 16-byte vectors and __int128 are returned in XMM0. */
typedef float __attribute__((vector_size(16))) V4f1335;
MS_ABI static V4f1335 give_v4(int w) { V4f1335 v = {0, 2, 3, 4}; v[0] = w; return v; }
#ifdef __SIZEOF_INT128__
MS_ABI static __int128 give_i128(int w) { return ((__int128)2 << 64) | w; }
#endif

/* Sprint 1336: 8-byte _Complex in RAX, larger through the hidden pointer. */
MS_ABI static _Complex float give_cf(int w) { _Complex float c; __real__ c = w; __imag__ c = 2; return c; }
MS_ABI static _Complex double give_cd(int w) { _Complex double c; __real__ c = w; __imag__ c = 2; return c; }

/* Sprint 1337: a leading attribute on a block scope declaration. */
MS_ABI static int give_int_1337(int a) { return a * 100; }
static int twice_1337(int (MS_ABI *f)(int), int v) { return f(f(v)); }
static int nested_1337(void) {
    MS_ABI int triple(int a) { return a * 3; }
    return twice_1337(triple, 2);
}
static int plain_1337(int a) { return a + 1; }
static int leak_1337(void) {
    MS_ABI int three = 3;
    int (*fp)(int) = plain_1337;
    MS_ABI int (*mp)(int) = give_int_1337;
    return fp(three) + mp(three);
}

/* Sprint 1338: returning a record call result across conventions. */
typedef struct { long long a, b; } Two1338;
typedef struct { double a; long long b; } Mix1338;
static Two1338 mk_two_1338(int s) { Two1338 v = {s, s + 1}; return v; }
MS_ABI static Two1338 ms_from_sysv_1338(int s) { return mk_two_1338(s); }
static Two1338 sysv_from_ms_1338(int s) { return ms_from_sysv_1338(s); }
MS_ABI static Mix1338 mk_mix_1338(int s) { Mix1338 v = {s, s + 1}; return v; }
static Mix1338 sysv_mix_1338(Mix1338 (MS_ABI *f)(int), int s) { return f(s); }

/* Sprint 1339: a complex argument to a scalar parameter passes the real part. */
MS_ABI static double cx_d_1339(double a) { return a; }
MS_ABI static int cx_i_1339(int a) { return a; }
MS_ABI static float cx_f_1339(int a, int b, int c, int d, float e) { return e; }
MS_ABI static _Bool cx_b_1339(_Bool a) { return a; }

int main(void) {
    /* 1 */
    int r1 = add4(1, 2, 3, 4);
    if (r1 != 1 + 4 + 9 + 16) {
        printf("Test 1 failed: %d\n", r1);
        return 1;
    }

    /* 2 */
    double r2 = addfp(1.0, 2.0, 3.0, 4.0);
    if (r2 != 1.0 + 4.0 + 9.0 + 16.0) {
        printf("Test 2 failed: %f\n", r2);
        return 2;
    }

    /* 3 */
    double r3 = interleave(10, 20.0, 30, 40.0);
    if (r3 != 100.0) {
        printf("Test 3 failed: %f\n", r3);
        return 3;
    }

    /* 4 */
    int r4 = add8(1, 2, 3, 4, 5, 6, 7, 8);
    if (r4 != 36) {
        printf("Test 4 failed: %d\n", r4);
        return 4;
    }

    /* 5 */
    SmallStruct s = make_small(123, 456);
    if (s.x != 123 || s.y != 456) {
        printf("Test 5a failed: %d %d\n", s.x, s.y);
        return 5;
    }

    MediumStruct m = make_medium(10, 20, 30);
    if (m.a != 10 || m.b != 20 || m.c != 30) {
        printf("Test 5b failed: %d %d %d\n", m.a, m.b, m.c);
        return 6;
    }

    int tm = take_medium(m);
    if (tm != 60) {
        printf("Test 5c failed: %d\n", tm);
        return 7;
    }

    /* 6 */
    int r6 = ms_sum(4, 10, 20, 30, 40);
    if (r6 != 100) {
        printf("Test 6 failed: %d\n", r6);
        return 8;
    }

    /* 7: function pointer call */
    int (MS_ABI *pfn)(int, int, int, int) = add4;
    int r7 = pfn(10, 20, 30, 40);
    if (r7 != 10 + 40 + 90 + 160) {
        printf("Test 7 failed: %d\n", r7);
        return 9;
    }

    /* 8: rsi/rdi preservation inside ms_abi function */
    int r8 = clobber_caller_regs(21);
    if (r8 != 42) {
        printf("Test 8 failed: %d\n", r8);
        return 10;
    }

    /* 9: record arguments from call results */
    ZC_CHECK(1, 1); ZC_CHECK(2, 5); ZC_CHECK(3, 14); ZC_CHECK(4, 30); ZC_CHECK(5, 55);
    ZC_CHECK(7, 140); ZC_CHECK(8, 204); ZC_CHECK(12, 650); ZC_CHECK(16, 1496);

    /* 10: inline ms_abi function pointer parameters */
    if (sysv_takes(tens, 2) != 2073 || ms_takes(tens) != 73 || proto_takes(tens, 5) != 53) {
        printf("Test 10 failed\n");
        return 12;
    }

    /* 11: 8-byte non-scalar arguments */
    V2i1333 v2 = {1, 2};
    _Complex int ci;
    __real__ ci = 1;
    __imag__ ci = 2;
    if (take_v2(v2, 7) != 1207 || take_ci(ci, 7) != 1207) {
        printf("Test 11 failed\n");
        return 13;
    }

    /* 12: 16-byte arguments */
    V4f1334 v4 = {1, 2, 3, 4};
    _Complex double cd;
    __real__ cd = 1;
    __imag__ cd = 2;
    if (take_v4(v4, 7) != 1407 || take_cd(cd, 7) != 1207) {
        printf("Test 12 failed\n");
        return 14;
    }
#ifdef __SIZEOF_INT128__
    int small = -1;
    if (take_i128(((__int128)2 << 64) | 1, 7) != 1207 || take_i128(small, 7) != -1093) {
        printf("Test 13 failed\n");
        return 15;
    }
#endif

    /* 14: 16-byte results */
    V4f1335 rv4 = give_v4(7);
    V4f1335 (MS_ABI *pv4)(int) = give_v4;
    if (rv4[0] != 7 || rv4[3] != 4 || pv4(9)[0] != 9) {
        printf("Test 14 failed\n");
        return 16;
    }
#ifdef __SIZEOF_INT128__
    __int128 r128 = give_i128(7);
    if ((int)r128 != 7 || (int)(r128 >> 64) != 2 || (int)(give_i128(3) + give_i128(4)) != 7) {
        printf("Test 15 failed\n");
        return 17;
    }
#endif

    /* 16: _Complex results */
    _Complex float gf = give_cf(7);
    _Complex double gd = give_cd(9);
    _Complex float (MS_ABI *pgf)(int) = give_cf;
    if (__real__ gf != 7 || __imag__ gf != 2 || __real__ gd != 9 || __imag__ gd != 2 || __real__ pgf(5) != 5) {
        printf("Test 16 failed\n");
        return 18;
    }

    /* 17: block scope leading attribute */
    if (nested_1337() != 18 || leak_1337() != 304) {
        printf("Test 17 failed\n");
        return 19;
    }

    /* 18: record results across conventions */
    Two1338 t1 = ms_from_sysv_1338(40), t2 = sysv_from_ms_1338(50);
    Mix1338 m1 = sysv_mix_1338(mk_mix_1338, 60);
    if (t1.a != 40 || t1.b != 41 || t2.a != 50 || t2.b != 51 || m1.a != 60 || m1.b != 61) {
        printf("Test 18 failed\n");
        return 20;
    }

    /* 19: complex to scalar parameter */
    _Complex double cz;
    __real__ cz = 7;
    __imag__ cz = 2;
    _Complex float cg = cz;
    _Complex int ck;
    __real__ ck = 0;
    __imag__ ck = 3;
    if (cx_d_1339(cz) != 7 || cx_i_1339(cg) != 7 || cx_f_1339(1, 2, 3, 4, cz) != 7 ||
        cx_d_1339(ck) != 0 || !cx_b_1339(ck)) {
        printf("Test 19 failed\n");
        return 21;
    }

    printf("ALL MS_ABI TESTS PASSED!\n");
    return 0;
}
