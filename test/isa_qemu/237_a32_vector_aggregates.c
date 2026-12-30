/* AAPCS32 VFP: records of one to four short vectors are homogeneous
 * aggregates; records over 8 bytes holding a binary64 long double pass by
 * value. */
#include <stdio.h>
typedef float __attribute__((vector_size(8))) V2f;
typedef float __attribute__((vector_size(16))) V4f;
typedef struct { V2f v; } One;
typedef struct { V4f v; } Quad;
typedef struct { V2f a, b; } Two;
typedef struct { long double a; int b; } Ld;
static float take(long p, One o, double y, Quad q, Two t, Ld l, float z, int w) {
    return p + o.v[0] * 10 + o.v[1] * 100 + (float)y + q.v[0] * 3 + q.v[3] * 1000 +
           t.a[1] * 5 + t.b[0] * 7 + (float)l.a * 11 + l.b * 13 + z + w * 10000;
}
int main(void) {
    One o = {{1, 2}};
    Quad q = {{3, 4, 5, 6}};
    Two t = {{7, 8}, {9, 10}};
    Ld l = {11, 12};
    float (*p)(long, One, double, Quad, Two, Ld, float, int) = take;
    printf("%g %g\n", take(1, o, 2.5, q, t, l, 0.25f, 9), p(1, o, 2.5, q, t, l, 0.25f, 9));
    return 0;
}
