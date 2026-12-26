/* Sprint 1314: unions that hold a vector, both directions against gcc.
 * expect: 4.0 16.0 29.0 0.0
 * expect: 104772.0
 * expect: 95131.0
 * expect: 260054.0
 * expect: 1827.0
 * expect: 4.0 16.0 29.0 0.0
 * expect: 104772.0
 * expect: 95131.0
 * expect: 260054.0
 * expect: 1827.0
 */
#include "s44_vector_union.h"
int printf(const char *, ...);

static float see(Uf f, Ul l, Ud d) { return f.f[0] + f.v[3] * 2 + l.v[1] * 3 + d.v[2] * 5; }
static Uf buildf(float a) { Uf u = { { a, a * 2, a * 3, a * 4 } }; return u; }
static Ul buildl(float a) { Ul u = { { a, a * 3, a * 5, a * 7 } }; return u; }
static Ud buildd(float a) { Ud u = { { a, a * 4, a * 7, a * 9 } }; return u; }

#define RUN(P) do {                                                          \
    Uf f = P##_uf(1);                                                        \
    Ul l = P##_ul(10);                                                       \
    Ud d = P##_ud(20);                                                       \
    printf("%.1f %.1f %.1f %.1f\n", f.f[3], l.v[3], d.v[3], (float)d.d * 0);  \
    printf("%.1f\n", P##_take(f, 2.5, l, 4, d));                             \
    printf("%.1f\n", P##_late(1, 2, 3, 4, 5, 6, l, 1, 2, 3, 4, 5, 6, f, 7, d)); \
    printf("%.1f\n", P##_var(2, f, l, d, P##_uf(30), P##_ul(40), P##_ud(50))); \
    printf("%.1f\n", P##_callback(see, buildf, buildl, buildd));             \
} while (0)

int main(void) {
    RUN(zc);
    RUN(gc);
    return 0;
}
