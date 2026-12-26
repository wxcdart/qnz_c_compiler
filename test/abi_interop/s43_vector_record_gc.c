#include "s43_vector_record.h"
#define P(n) gc_##n
#define FOLD gc_fold
static float FOLD(Vr s) { return s.v[0] + s.v[1] * 3 + s.v[2] * 7 + s.v[3] * 11; }
static Vr saved = { { 9, 8, 7, 6 } };
Vr P(make)(float a) { Vr s = { { a, a + 1, a + 2, a + 3 } }; return s; }
float P(sum)(Vr a, double d, struct Nest n, Un u) {
    return FOLD(a) + (float)d * 1000 + FOLD(n.in) * 10 + u.v[0] + u.v[3] * 100;
}
float P(late)(long a, long b, long c, long d, long e, long f, Vr s, long g) {
    return FOLD(s) + a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 700;
}
float P(full)(double a, double b, double c, double d, double e, double f, double g, double h, int i, Vr s, int j) {
    return FOLD(s) + (float)(a + b + c + d + e + f + g + h * 2) * 1000 + i * 100000 + j * 500;
}
float P(var)(int n, ...) {
    va_list ap;
    float sum = 0;
    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        Vr s = va_arg(ap, Vr);
        long k = va_arg(ap, long);
        sum = sum * 2 + FOLD(s) + k;
    }
    va_end(ap);
    return sum;
}
Vr P(forward)(Vr *p, int how) {
    if (how == 0) return *p;
    if (how == 1) return saved;
    if (how == 2) return P(make)(40);
    if (how == 3) return (Vr){ { 4, 3, 2, 1 } };
    if (how == 4) return p[1];
    return how > 5 ? *p : saved;
}
float P(callback)(float (*f)(Vr, int), Vr (*g)(float)) {
    Vr s = g(5);
    Vr t;
    t = g(6);
    return f(s, 1) + f(t, 2) * 3 + f(g(7), 3) * 5 + f(saved, 4);
}
