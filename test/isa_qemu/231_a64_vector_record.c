/* Sprint 1413: records of short vectors travel in SIMD registers on AArch64.
 * Fixed, stack-overflow, returned, indirect and nested-function paths. */
#include <stdio.h>

typedef float __attribute__((vector_size(16))) V4f;
typedef float __attribute__((vector_size(8))) V2f;
typedef int __attribute__((vector_size(8))) V2i;
typedef struct { V4f v; } Vec;
typedef struct { V2f v; } Vec2f;
typedef struct { V2f a; V2i b; } Vec2x2;

static int sum(Vec a, Vec2f b, Vec2x2 c) {
    return (int)(a.v[0] + a.v[3] + b.v[1] + c.a[0] + (float)c.b[1]);
}

static int late(double d1, double d2, double d3, double d4, double d5,
                double d6, double d7, Vec2x2 c, double d8, Vec a) {
    return (int)(d1 + d7 + d8 + c.a[1] + (float)c.b[0] + a.v[2]);
}

static Vec2x2 mk(int k) {
    Vec2x2 r;
    r.a = (V2f){(float)k, (float)(k + 1)};
    r.b = (V2i){k + 2, k + 3};
    return r;
}

int main(void) {
    int bias = 100;
    Vec a = {{1, 2, 3, 4}};
    Vec2f b = {{5, 6}};
    Vec2x2 c = mk(7);
    int (*fp)(Vec, Vec2f, Vec2x2) = sum;
    int nest(Vec x) { return (int)(x.v[0] + x.v[1] * 10 + x.v[3] * 100) + bias; }
    int nest2(int n, Vec2x2 y) { return n + (int)y.a[0] + y.b[1] + bias; }
    int (*np)(Vec) = nest;
    int (*np2)(int, Vec2x2) = nest2;
    Vec2x2 r = mk(20);

    printf("%d %d\n", sum(a, b, c), fp(a, b, c));
    printf("%d\n", late(1, 2, 3, 4, 5, 6, 7, c, 8, a));
    printf("%d %d %d %d\n", (int)r.a[0], (int)r.a[1], r.b[0], r.b[1]);
    printf("%d %d\n", nest(a), np(a));
    printf("%d %d\n", nest2(3, c), np2(3, c));
    return 0;
}
