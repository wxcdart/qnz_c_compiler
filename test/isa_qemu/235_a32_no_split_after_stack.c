/* AAPCS32 C.5: a record never splits between r3 and the stack once an
 * earlier argument (here a ninth double) is on the stack. */
#include <stdio.h>
typedef struct { long a, b; } P;
typedef struct { short a, b, c; } S3;
#define D double p0,double p1,double p2,double p3,double p4,double p5,double p6,double p7
#define V 1,2,3,4,5,6,7,8
static long named(D, P a, long z, double y, P b, int w) {
    return (long)(p0 + p7 * 10) + a.a * 100 + a.b * 1000 + z * 10000 + (long)(y * 2) + b.a * 100000 + b.b * 7 + w;
}
static long shorts(D, long x, long z, long u, double y, S3 b, int w) {
    return x + z * 10 + u * 100 + (long)(y * 2) + b.a * 1000 + b.b * 10000 + b.c * 100000 + w;
}
int main(void) {
    P a = {1, 2}, b = {3, 4};
    S3 s = {5, 6, 7};
    long (*pn)(D, P, long, double, P, int) = named;
    long (*ps)(D, long, long, long, double, S3, int) = shorts;
    printf("%ld %ld\n", named(V, a, 7, 2.5, b, 9), pn(V, a, 7, 2.5, b, 9));
    printf("%ld %ld\n", shorts(V, 1, 2, 3, 2.5, s, 9), ps(V, 1, 2, 3, 2.5, s, 9));
    return 0;
}
