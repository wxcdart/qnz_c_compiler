/* A vector sharing a union changes class with what shares it (Sprint 1314):
 * a float array gives SSE, SSE (two XMM registers), a long gives INTEGER, SSE,
 * a double keeps SSE, SSEUP (one XMM register). */
#include <stdarg.h>
typedef float __attribute__((vector_size(16))) V4f;
typedef union { V4f v; float f[4]; } Uf;
typedef union { V4f v; long l; } Ul;
typedef union { V4f v; double d; } Ud;

#define DECLARE(P)                                                        \
    Uf P##_uf(float a); Ul P##_ul(float a); Ud P##_ud(float a);            \
    float P##_take(Uf f, double x, Ul l, long y, Ud d);                    \
    float P##_late(long a, long b, long c, long d, long e, long g, Ul l,   \
                   double x1, double x2, double x3, double x4, double x5,  \
                   double x6, Uf f, double x7, Ud u);                      \
    float P##_var(int n, ...);                                             \
    float P##_callback(float (*t)(Uf, Ul, Ud), Uf (*f)(float),             \
                       Ul (*l)(float), Ud (*d)(float));
DECLARE(zc)
DECLARE(gc)
