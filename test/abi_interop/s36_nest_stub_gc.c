#include "s36_nest_stub.h"
int printf(const char *, ...);
static void run_gc(void (*drive)(cb_big, cb_fp)) {
    volatile int base = 1000; /* captured, so the pointer goes through a stub */
    int big_gc(D3 x, long y, L3 z, int w) {
        printf("%g %g %g %ld %ld %ld %ld %d\n", x.a, x.b, x.c, y, z.a, z.b, z.c, w + base);
        return 0;
    }
    int fp_gc(double a, double b, double c, double d, double e, double f, double g,
                 D2 p, DI q, V4 v, double t) {
        printf("%g %g %g %g %ld %g %g %g %d\n", a + g, b + c + d + e + f, p.a, p.b, q.b,
               q.a, v[0] + v[3], t, base);
        return 0;
    }
    drive(big_gc, fp_gc);
}
void gc_drive(cb_big big, cb_fp fp) {
    D3 x = {1, 2, 3};
    L3 z = {4, 5, 6};
    D2 p = {8, 9};
    DI q = {10, 11};
    V4 v = {12, 13, 14, 15};
    big(x, 7, z, 2);
    fp(1, 2, 3, 4, 5, 6, 7, p, q, v, 16);
}
void gc_call_zc(void) { run_gc(zc_drive); }
