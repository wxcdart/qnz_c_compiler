/* isa-ref-std: gnu17 */
/* Sprint 1652: a struct passed to a function declared with () must be placed
 * as the prototyped definition expects. AArch32 sent float records in core
 * registers and lost the 8-byte alignment of larger records. */
#include <stdio.h>

typedef struct { float a, b; } f2;
typedef struct { double a, b; } d2;
typedef struct { float a; } f1;
typedef struct { int a; double b; float c; } mix;
typedef struct { long long a; float b; } lf;

float take_f2();
double take_mix();
double take_d2();
double take_wide();

int main(void) {
    volatile float v = 1.5f;
    f2 a = {v, v + 1};
    f1 s = {v + 2};
    d2 d = {v * 3, v * 5};
    float (*volatile p)() = take_f2;
    printf("%g\n", (double)take_f2(a));
    printf("%g\n", (double)p(a));
    printf("%g\n", take_mix((char)3, s, v, 7LL, a, "x", v, s));
    printf("%g\n", take_d2(v, d, 4, a));
    mix m = {1, v, v + 1};
    lf l = {5, v};
    printf("%g\n", take_wide(2, m, l, v, m));
    return 0;
}

float take_f2(f2 x) { return x.a * 10 + x.b; }

double take_mix(int c, f1 s, double x, long long n, f2 a, const char *t, double y, f1 u) {
    return c + s.a * 10 + x * 100 + (double)n * 1000 + a.b * 10000 + t[0] + y + u.a;
}

double take_d2(double x, d2 d, int k, f2 a) { return x + d.a * 10 + d.b * 100 + k * 1000 + a.a; }

double take_wide(int k, mix m, lf l, double x, mix n) {
    return k + m.a * 10 + m.b * 100 + m.c * 1000 + (double)l.a * 10000 + l.b + x + n.b * 100000;
}
