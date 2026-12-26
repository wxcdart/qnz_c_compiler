#include "s38_vec8.h"
int printf(const char *, ...);
v2si zc_add(v2si, int, v2si);
v2sf zc_half(v2sf, double, v2sf);
v4hi zc_past(double, double, double, double, double, double, double, v4hi, v4hi, long, v4hi);
int zc_va(v2si, int, ...);
v2si gc_add(v2si a, int k, v2si b) { a[0] += b[0] + k; a[1] += b[1]; return a; }
v2sf gc_half(v2sf a, double k, v2sf b) { a[0] += b[0] + (float)k; a[1] += b[1]; return a; }
v4hi gc_past(double a, double b, double c, double d, double e, double f, double g,
              v4hi x, v4hi y, long z, v4hi w) {
    x[0] += y[0] + w[0] + (short)(a + g + z); x[3] += y[3] + w[3]; return x;
}
int gc_va(v2si first, int n, ...) {
    va_list ap; va_start(ap, n);
    int sum = first[0] * 1000 + first[1];
    for (int i = 0; i < n; i++) { v2si v = va_arg(ap, v2si); sum += v[0] + v[1]; }
    va_end(ap);
    return sum;
}
v2sf gc_global;
void gc_call_zc(void) {
    v2si a = {1, 2}, b = {30, 40};
    v2si r = zc_add(a, 500, b);
    printf("%d %d\n", r[0], r[1]);
    gc_global = (v2sf){1.5f, 2.5f};
    v2sf y = {4, 8};
    v2sf (*volatile fp)(v2sf, double, v2sf) = zc_half;
    v2sf s = fp(gc_global, 16, y);
    printf("%g %g\n", s[0], s[1]);
    v4hi x = {1, 2, 3, 4}, u = {10, 20, 30, 40}, w = {100, 200, 300, 400};
    v4hi t = zc_past(1, 2, 3, 4, 5, 6, 7, x, u, 1000, w);
    printf("%d %d %d %d\n", t[0], t[1], t[2], t[3]);
    printf("%d\n", zc_va(a, 2, b, r));
}
