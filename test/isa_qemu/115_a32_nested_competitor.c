/* Sprint 750: large nested AArch32 competitor signatures (744 residual).
 * Nested callees were excluded from VFP group placement, nested HFA
 * parameters lost their struct members during registration, by-ref FP
 * captures were group-saved as if they arrived in S lanes, and the
 * trampoline stub re-marshalled with legacy 8-byte unit geometry, so
 * direct calls were silently wrong and indirect calls garbage. Group
 * placement now covers caller, callee and both trampoline twins at
 * word level, including the hidden sret word. */
#if defined(__arm__)
#include <stdio.h>
struct H { float a, b; };
struct D { double a, b; };
struct Big { double a, b, c; };
typedef struct { float a, b, c, d; } F4;
typedef float v4 __attribute__((vector_size(16)));
int main(void) {
    int base = 1000;
    double cap = 7;
    double nest(float a1, float a2, float a3, float a4, float a5, float a6,
                float a7, float a8, float a9, float a10, float a11, float a12,
                float _Complex c, struct H h, double d, float tail, int n) {
        return a1 + a2 + a3 + a4 + a5 + a6 + a7 + a8 + a9 + a10 + a11 + a12
             + __real__ c + __imag__ c + h.a + h.b + d + tail + n + base;
    }
    double n1(float a, float b, float c, float d, float e, float f, float g,
              float h, float i, float j, float k, float l, double _Complex cx,
              struct D hd, float tail, long long n) {
        return a + b + c + d + e + f + g + h + i + j + k + l
             + __real__ cx + __imag__ cx + hd.a + hd.b + tail + n + base + cap;
    }
    double n2(float a, float b, float c, float d, float e, float f, float g,
              float h, float i, float j, float k, float l, float m, F4 q,
              double dd, int n) {
        return a + b + c + d + e + f + g + h + i + j + k + l + m
             + q.a + q.b + q.c + q.d + dd + n + base;
    }
    struct Big nbig(float a, float b, float c, float d, float e, float f,
                    float g, float h, float i, float j, float k, float l,
                    float _Complex cx, struct H hd, double dd, int n) {
        struct Big r = {a + b + c + d + e + f + g + h + i + j + k + l
                        + __real__ cx + __imag__ cx + hd.a + hd.b + dd + n + base,
                        2, 3};
        return r;
    }
    double nvec(float a, float b, float c, float d, float e, float f, float g,
                float h, float i, float j, float k, float l, v4 v, float tail,
                int n) {
        return a + b + c + d + e + f + g + h + i + j + k + l
             + v[0] + v[1] + v[2] + v[3] + tail + n + base;
    }
    struct H h = {100, 200};
    struct D hd = {100, 200};
    F4 q = {10, 20, 30, 40};
    v4 v = {10, 20, 30, 40};
    double (*fp)(float, float, float, float, float, float, float, float,
                 float, float, float, float, float _Complex, struct H,
                 double, float, int) = nest;
    double (*p1)(float, float, float, float, float, float, float, float,
                 float, float, float, float, double _Complex, struct D,
                 float, long long) = n1;
    double (*p2)(float, float, float, float, float, float, float, float,
                 float, float, float, float, float, F4, double, int) = n2;
    struct Big (*pbig)(float, float, float, float, float, float, float, float,
                       float, float, float, float, float _Complex, struct H,
                       double, int) = nbig;
    double (*pvec)(float, float, float, float, float, float, float, float,
                   float, float, float, float, v4, float, int) = nvec;
    printf("%g %g\n",
           nest(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 20.0f + 30.0iF, h,
                400, 500, 600),
           fp(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 20.0f + 30.0iF, h,
              400, 500, 600));
    printf("%g %g\n",
           n1(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 20 + 30i, hd, 400, 500),
           p1(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 20 + 30i, hd, 400, 500));
    printf("%g %g\n",
           n2(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, q, 400, 500),
           p2(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, q, 400, 500));
    struct Big r1 = nbig(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12,
                         20.0f + 30.0iF, h, 400, 500);
    struct Big r2 = pbig(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12,
                         20.0f + 30.0iF, h, 400, 500);
    printf("%g %g\n", r1.a, r2.a);
    printf("%g %g\n",
           nvec(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, v, 400, 500),
           pvec(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, v, 400, 500));
    return 0;
}
#else
int main(void) { return 0; }
#endif
