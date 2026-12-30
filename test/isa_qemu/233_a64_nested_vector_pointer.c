/* Sprint 1416: nested functions with vector parameters, called directly and
 * through pointers, including past the SIMD argument registers. */
#include <stdio.h>

typedef float __attribute__((vector_size(16))) V4f;
typedef int __attribute__((vector_size(8))) V2i;

int main(void) {
    int k = 10;
    V4f a = {1, 2, 3, 4};
    V2i b = {5, 6};
    int f(V4f x) { return (int)(x[0] + x[3] * 10) + k; }
    int g(V2i x) { return x[0] + x[1] * 10 + k; }
    int h(long p, V4f x, V2i y, double d) { return (int)(p + x[1] + (float)y[1] + d) + k; }
    int m(V4f a0, V4f a1, V4f a2, V4f a3, V4f a4, V4f a5, V4f a6, V2i s, V4f t, V4f u, V2i v) {
        return (int)(a0[0] + a6[1] + t[2] + u[3]) + s[0] * 100 + v[1] * 1000 + k;
    }
    int (*fp)(V4f) = f;
    int (*gp)(V2i) = g;
    int (*hp)(long, V4f, V2i, double) = h;
    int (*mp)(V4f, V4f, V4f, V4f, V4f, V4f, V4f, V2i, V4f, V4f, V2i) = m;

    printf("%d %d\n", f(a), fp(a));
    printf("%d %d\n", g(b), gp(b));
    printf("%d %d\n", h(1, a, b, 7), hp(1, a, b, 7));
    printf("%d %d\n", m(a, a, a, a, a, a, a, b, a, a, b), mp(a, a, a, a, a, a, a, b, a, a, b));
    return 0;
}
