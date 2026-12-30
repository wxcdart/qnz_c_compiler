/* Sprint 1435: unions and over-aligned records passed by value on AArch32,
 * named and unnamed, direct, through a pointer and into a nested function. */
#include <stdarg.h>
#include <stdio.h>

typedef union { long long l[2]; int i[4]; } U;
typedef union { double d; int i[3]; } Ud;
typedef struct { int a, b; } __attribute__((aligned(16))) Al;
typedef struct { double a, b; } D2;

static int named(int x, U u, Al s, Ud d, int y) {
    int r = x * 7 + u.i[0] + u.i[3] * 10 + s.a * 100 + s.b * 1000 + d.i[2] * 3 + y;
    u.i[0] = s.a = d.i[2] = 0;
    return r;
}

static int unnamed(int n, ...) {
    va_list ap;
    int r = 0;
    va_start(ap, n);
    for (int k = 0; k < n; k++) {
        U u = va_arg(ap, U);
        Al s = va_arg(ap, Al);
        Ud d = va_arg(ap, Ud);
        D2 f = va_arg(ap, D2);
        int y = va_arg(ap, int);
        r = r * 31 + u.i[0] + u.i[3] * 10 + s.a * 100 + s.b * 1000 + d.i[2] * 3 +
            (int)(f.a * 5 + f.b * 9) + y;
    }
    va_end(ap);
    return r;
}

/* Sprint 1436: named records of a variadic function follow the same rules. */
static int named_va(U u, Al s, Ud d, D2 f, ...) {
    va_list ap;
    va_start(ap, f);
    U v = va_arg(ap, U);
    int y = va_arg(ap, int);
    va_end(ap);
    return u.i[0] + u.i[3] * 10 + s.a * 100 + s.b * 1000 + d.i[2] * 3 +
           (int)(f.a * 5 + f.b * 9) + v.i[3] * 17 + y;
}

/* Sprint 1437: unnamed vectors, and unnamed records that are call results. */
typedef int __attribute__((vector_size(16))) V4i;
typedef struct { double d; } D1;

static D1 mk_d1(int s) {
    D1 v;
    v.d = s;
    return v;
}

static int vectors(int n, ...) {
    va_list ap;
    va_start(ap, n);
    V4i v = va_arg(ap, V4i);
    D1 a = va_arg(ap, D1);
    long z = va_arg(ap, long);
    D1 b = va_arg(ap, D1);
    va_end(ap);
    return n + v[0] + v[3] * 10 + (int)a.d * 100 + (int)z * 1000 + (int)b.d * 10000;
}

int main(void) {
    U u = {{0, 0}};
    Al s = {2, 3};
    Ud d;
    D2 f = {1.5, 2.5};
    int bias = 11;
    int (*p)(int, U, Al, Ud, int) = named;
    u.i[0] = 4;
    u.i[3] = 5;
    d.i[2] = 6;
    int nested(int x, U a, Al b, Ud c) {
        return bias + x + a.i[3] + b.b * 10 + c.i[2] * 100;
    }
    int (*q)(int, U, Al, Ud) = nested;
    printf("%d %d %d\n", named(1, u, s, d, 8), p(2, u, s, d, 9), q(3, u, s, d));
    printf("%d %d\n", unnamed(1, u, s, d, f, 7), unnamed(3, u, s, d, f, 1, u, s, d, f, 2, u, s, d, f, 3));
    int (*volatile r)(U, Al, Ud, D2, ...) = named_va;
    printf("%d %d\n", named_va(u, s, d, f, u, 6), r(u, s, d, f, u, 9));
    V4i w = {1, 2, 3, 4};
    printf("%d\n", vectors(1, w, mk_d1(5), 7L, mk_d1(8)));
    printf("%d %d %d\n", u.i[0], s.a, d.i[2]);
    return 0;
}
