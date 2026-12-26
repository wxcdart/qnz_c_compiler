#include "s44_vector_union.h"
#define P(n) zc_##n
#define FOLD(u) ((u).v[0] + (u).v[1] * 3 + (u).v[2] * 7 + (u).v[3] * 11)
Uf P(uf)(float a) { Uf u = { { a, a + 1, a + 2, a + 3 } }; return u; }
Ul P(ul)(float a) { Ul u = { { a, a + 2, a + 4, a + 6 } }; return u; }
Ud P(ud)(float a) { Ud u = { { a, a + 3, a + 6, a + 9 } }; return u; }
float P(take)(Uf f, double x, Ul l, long y, Ud d) {
    return FOLD(f) + (float)x * 1000 + FOLD(l) * 10 + y * 10000 + FOLD(d) * 100;
}
float P(late)(long a, long b, long c, long d, long e, long g, Ul l,
              double x1, double x2, double x3, double x4, double x5,
              double x6, Uf f, double x7, Ud u) {
    return FOLD(l) + FOLD(f) * 10 + FOLD(u) * 100 + a + b * 2 + c * 3 + d * 4 + e * 5 + g * 6 +
           (float)(x1 + x2 + x3 + x4 + x5 + x6 + x7 * 2) * 1000;
}
float P(var)(int n, ...) {
    va_list ap;
    float sum = 0;
    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        Uf f = va_arg(ap, Uf);
        Ul l = va_arg(ap, Ul);
        Ud d = va_arg(ap, Ud);
        sum = sum * 2 + FOLD(f) + FOLD(l) * 10 + FOLD(d) * 100;
    }
    va_end(ap);
    return sum;
}
float P(callback)(float (*t)(Uf, Ul, Ud), Uf (*f)(float), Ul (*l)(float), Ud (*d)(float)) {
    Uf a = f(5);
    Ud b;
    b = d(6);
    return t(a, l(7), b) + t(f(8), l(9), d(10)) * 3;
}
