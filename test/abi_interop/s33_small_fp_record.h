/* Records of one eightbyte made only of float/double (x86-64 SSE class). */
#include <stdarg.h>
typedef struct { float x, y; } V2;
typedef struct { double d; } D1;
typedef struct { float f; } F1;
typedef union { double d; float f; } UF;
typedef struct { float a[2]; } A2;

#define DECLARE(P) \
    V2 P##_v2(float a, float b); D1 P##_d1(double d); F1 P##_f1(float f); \
    UF P##_uf(double d); A2 P##_a2(float a); \
    double P##_take(V2 a, D1 b, F1 c, UF d, A2 e, int k, double z); \
    double P##_many(V2 a, V2 b, V2 c, V2 d, V2 e, V2 f, V2 g, V2 h, V2 i, F1 j, D1 k, int n, V2 l); \
    double P##_var(V2 a, D1 b, ...); \
    double P##_cb(V2 (*fn)(V2, F1), D1 (*md)(double));
DECLARE(zc)
DECLARE(gc)

#define DEFINE(P, O) \
    V2 P##_v2(float a, float b) { V2 v = { a, b }; return v; } \
    D1 P##_d1(double d) { D1 v = { d }; return v; } \
    F1 P##_f1(float f) { F1 v = { f }; return v; } \
    UF P##_uf(double d) { UF u; u.d = d; return u; } \
    A2 P##_a2(float a) { static A2 g; A2 *p = &g; g.a[0] = a; g.a[1] = a * 2; return *p; } \
    double P##_take(V2 a, D1 b, F1 c, UF d, A2 e, int k, double z) { \
        return a.x + 10 * a.y + 100 * b.d + 1000 * c.f + 10000 * d.d + e.a[0] * 5 + e.a[1] * 7 + k * 17 + z * 19; } \
    double P##_many(V2 a, V2 b, V2 c, V2 d, V2 e, V2 f, V2 g, V2 h, V2 i, F1 j, D1 k, int n, V2 l) { \
        return a.x + 2 * b.y + 3 * c.x + 4 * d.y + 5 * e.x + 6 * f.y + 7 * g.x + 8 * h.y + 9 * i.x \
            + 10 * i.y + 11 * j.f + 12 * k.d + 13 * n + 14 * l.x + 15 * l.y; } \
    double P##_var(V2 a, D1 b, ...) { \
        va_list ap; va_start(ap, b); double s = a.x + 2 * a.y + 4 * b.d; \
        for (int i = 0; i < 4; i++) { \
            V2 q = va_arg(ap, V2); D1 r = va_arg(ap, D1); F1 t = va_arg(ap, F1); int k = va_arg(ap, int); \
            s = s * 3 + q.x + 2 * q.y + 4 * r.d + 8 * t.f + 16 * k; } \
        va_end(ap); return s; } \
    double P##_cb(V2 (*fn)(V2, F1), D1 (*md)(double)) { \
        V2 r = fn(O##_v2(1, 2), O##_f1(3)); D1 s = md(4); return r.x + 10 * r.y + 100 * s.d; }
