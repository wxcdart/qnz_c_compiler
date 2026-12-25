/* ABI interop: s33 float/double records of at most 8 bytes travel in XMM
 * registers (shared main, compiled by BOTH compilers)
 * expect: 1 2 3 4 5 14
 * expect: 54507 54507
 * expect: 248 248
 * expect: 4265 4265
 * expect: 464 464
 */
#include <stdio.h>
#include "s33_small_fp_record.h"

static V2 mix(V2 a, F1 b) { V2 r = { a.x + b.f, a.y * b.f }; return r; }

#define RUN(P) do { \
    V2 a = P##_v2(1, 2); D1 b = P##_d1(3); F1 c = P##_f1(4); UF d = P##_uf(5); A2 e = P##_a2(7); \
    out[0] = P##_take(a, b, c, d, e, 2, 1); \
    out[1] = P##_many(a, a, a, a, a, a, a, a, a, c, b, 3, a); \
    out[2] = P##_var(a, b, a, b, c, 1, a, b, c, 2, a, b, c, 3, a, b, c, 4); \
    out[3] = P##_cb(mix, P##_d1); } while (0)

int main(void) {
    V2 v = zc_v2(1, 2); D1 d = gc_d1(3); F1 f = zc_f1(4); UF u = gc_uf(5); A2 g = zc_a2(7);
    printf("%g %g %g %g %g %g\n", v.x, v.y, d.d, f.f, u.d, g.a[1]);
    double z[4], h[4];
    { double *out = z; RUN(zc); }
    { double *out = h; RUN(gc); }
    for (int i = 0; i < 4; i++) printf("%.0f %.0f\n", z[i], h[i]);
    return 0;
}
