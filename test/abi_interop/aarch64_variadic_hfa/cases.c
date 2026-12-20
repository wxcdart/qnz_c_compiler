#include <stdarg.h>
#include <string.h>
typedef struct { float x, y; } F2;
typedef struct { F2 a; float b[2]; } N4;
typedef struct { double x, y, z, w; } D4;
typedef struct { _Float16 a[3]; } H3;
typedef struct { long double x, y; } Q2;
typedef union { float first; float a[3]; } U3;
typedef struct { _Complex float x; float y; } CX3;
typedef struct { int x, y; } I2;
/* AArch64 little-endian IEEE binary128. Nonzero low words check exact
 * preservation, rather than comparing a narrowed double approximation. */
static const unsigned long long qbits[4] = {
    0x123456789abcdef0ULL, 0x3fff400000000000ULL,
    0xfedcba9876543210ULL, 0xbfff800000000000ULL,
};
int fit(int tag, ...);
int spill(int tag, ...);
int named(F2 head, int tag, ...);
int large(int tag, ...);
int gpfull(int tag, ...);
int half_and_union(int tag, ...);
int quad(int tag, ...);
int named_stack(double a, double b, double c, double d, double e, double f, double g, F2 tail, int tag, ...);
int complex_and_int(int tag, ...);
int expressions(int tag, ...);
#ifndef CALLEE_ONLY
#if !defined(ONLY) || ONLY == 10
static F2 global_f = {1.25f, 2.75f};
static __attribute__((noinline)) F2 counted_f(int *calls) {
    ++*calls;
    return global_f;
}
#endif
int main(void) {
    F2 f = {1.25f, 2.75f};
    N4 n = {{1.25f, 2.75f}, {3.5f, 4.5f}};
    D4 d = {11.25, 12.5, 13.75, 14.0};
    int (*indirect)(int, ...) = fit;
#if !defined(ONLY) || ONLY == 1
    if (!indirect(10, 1., 2., 3., 4., 5., 6., f, 55, 41.)) return 1;
#endif
#if !defined(ONLY) || ONLY == 2
    if (!spill(20, 1., 2., 3., 4., 5., 6., 7., f, 56, 42.)) return 2;
#endif
#if !defined(ONLY) || ONLY == 3
    if (!named(f, 30, 43., n, 57, 44.)) return 3;
#endif
#if !defined(ONLY) || ONLY == 4
    if (!large(40, d, 58, 45., d, 59)) return 4;
#endif
#if !defined(ONLY) || ONLY == 5
    if (!gpfull(50, 1, 2, 3, 4, 5, 6, 7, 8, f, 60, 46.)) return 5;
#endif
#if !defined(ONLY) || ONLY == 6
    H3 h = {{(_Float16)1.25f, (_Float16)2.5f, (_Float16)3.75f}};
    if (!half_and_union(61, h, (U3){.a = {4.25f, 5.5f, 6.75f}}, 62, 47.)) return 6;
#endif
#if !defined(ONLY) || ONLY == 7
    Q2 q;
    memcpy(&q, qbits, sizeof q);
    if (!quad(70, 1., q, 2., 3., 4., 5., 1, 2, 3, 4, 5, 6, 7, 8, q, 71, 48.)) return 7;
#endif
#if !defined(ONLY) || ONLY == 8
    if (!named_stack(1., 2., 3., 4., 5., 6., 7., f, 80, 49., 81)) return 8;
#endif
#if !defined(ONLY) || ONLY == 9
    CX3 cx;
    __real__ cx.x = 1.5f; __imag__ cx.x = -2.25f; cx.y = 3.75f;
    if (!complex_and_int(90, (I2){123, 456}, cx, 50., 91)) return 9;
#endif
#if !defined(ONLY) || ONLY == 10
    F2 a[] = {{1.25f, 2.75f}}, *p = a;
    int calls = 0;
    if (!expressions(100, (F2){1.25f, 2.75f}, *p, a[0], global_f, counted_f(&calls), 101) ||
        calls != 1) return 10;
#endif
    (void)d; (void)n; (void)f; (void)indirect;
    return 0;
}
#endif
#ifndef CALLER_ONLY
static int same_f(F2 f) { return f.x == 1.25f && f.y == 2.75f; }
static int same_d(D4 d) { return d.x == 11.25 && d.y == 12.5 && d.z == 13.75 && d.w == 14.0; }
int fit(int tag, ...) {
    va_list ap; va_start(ap, tag); int ok = tag == 10;
    for (int i = 1; i <= 6; ++i) { double v = va_arg(ap, double); ok &= v == i; }
    F2 f = va_arg(ap, F2); int i = va_arg(ap, int); double d = va_arg(ap, double);
    va_end(ap); return ok && same_f(f) && i == 55 && d == 41.;
}
int spill(int tag, ...) {
    va_list ap; va_start(ap, tag); int ok = tag == 20;
    for (int i = 1; i <= 7; ++i) { double v = va_arg(ap, double); ok &= v == i; }
    F2 f = va_arg(ap, F2); int i = va_arg(ap, int); double d = va_arg(ap, double);
    va_end(ap); return ok && same_f(f) && i == 56 && d == 42.;
}
int named(F2 head, int tag, ...) {
    va_list ap; va_start(ap, tag);
    double a = va_arg(ap, double); N4 n = va_arg(ap, N4);
    int i = va_arg(ap, int); double b = va_arg(ap, double); va_end(ap);
    return tag == 30 && same_f(head) && a == 43. && same_f(n.a) && n.b[0] == 3.5f && n.b[1] == 4.5f && i == 57 && b == 44.;
}
int large(int tag, ...) {
    va_list ap; va_start(ap, tag);
    D4 a = va_arg(ap, D4); int i = va_arg(ap, int); double f = va_arg(ap, double);
    D4 b = va_arg(ap, D4); int j = va_arg(ap, int); va_end(ap);
    return tag == 40 && same_d(a) && i == 58 && f == 45. && same_d(b) && j == 59;
}
int gpfull(int tag, ...) {
    va_list ap; va_start(ap, tag); int ok = tag == 50;
    for (int i = 1; i <= 8; ++i) { int v = va_arg(ap, int); ok &= v == i; }
    F2 f = va_arg(ap, F2); int i = va_arg(ap, int); double d = va_arg(ap, double);
    va_end(ap); return ok && same_f(f) && i == 60 && d == 46.;
}
int half_and_union(int tag, ...) {
    va_list ap; va_start(ap, tag);
    H3 h = va_arg(ap, H3);
    va_list copy; va_copy(copy, ap);
    U3 u = va_arg(ap, U3); U3 again = va_arg(copy, U3); va_end(copy);
    int i = va_arg(ap, int); double f = va_arg(ap, double); va_end(ap);
    return tag == 61 && h.a[0] == 1.25f && h.a[1] == 2.5f && h.a[2] == 3.75f &&
           u.a[0] == 4.25f && u.a[1] == 5.5f && u.a[2] == 6.75f &&
           memcmp(&u, &again, sizeof u) == 0 && i == 62 && f == 47.;
}
int quad(int tag, ...) {
    va_list ap; va_start(ap, tag);
    double a = va_arg(ap, double); Q2 first = va_arg(ap, Q2);
    int ok = tag == 70 && a == 1. && memcmp(&first, qbits, sizeof first) == 0;
    for (int i = 2; i <= 5; ++i) { double v = va_arg(ap, double); ok &= v == i; }
    /* The eighth int makes one 8-byte stack slot; Q2 needs a 16-byte
     * alignment gap, then the trailing integer and FP scalar follow. */
    for (int j = 1; j <= 8; ++j) { int v = va_arg(ap, int); ok &= v == j; }
    Q2 second = va_arg(ap, Q2); int i = va_arg(ap, int); double f = va_arg(ap, double);
    va_end(ap);
    return ok && memcmp(&second, qbits, sizeof second) == 0 && i == 71 && f == 48.;
}
int named_stack(double a, double b, double c, double d, double e, double f, double g, F2 tail, int tag, ...) {
    va_list ap; va_start(ap, tag);
    double v = va_arg(ap, double); int i = va_arg(ap, int); va_end(ap);
    return a == 1. && b == 2. && c == 3. && d == 4. && e == 5. && f == 6. && g == 7. &&
           same_f(tail) && tag == 80 && v == 49. && i == 81;
}
int complex_and_int(int tag, ...) {
    va_list ap; va_start(ap, tag);
    I2 i = va_arg(ap, I2); CX3 cx = va_arg(ap, CX3);
    double f = va_arg(ap, double); int n = va_arg(ap, int); va_end(ap);
    return tag == 90 && i.x == 123 && i.y == 456 && __real__ cx.x == 1.5f &&
           __imag__ cx.x == -2.25f && cx.y == 3.75f && f == 50. && n == 91;
}
int expressions(int tag, ...) {
    va_list ap; va_start(ap, tag); int ok = tag == 100;
    for (int j = 0; j < 5; ++j) { F2 f = va_arg(ap, F2); ok &= same_f(f); }
    int i = va_arg(ap, int);
    va_end(ap); return ok && i == 101;
}
#endif
