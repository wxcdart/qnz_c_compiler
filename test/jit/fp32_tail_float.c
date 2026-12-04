/* A float-valued return expression that lowers through the tail-call path:
 * (1) an inline builtin (crealf) used to be returned in the integer register;
 * (2) a sibling call to a float function kept a dead widening of the result
 * that could be allocated to the FP return register (seen on aarch64). */
#include <stdio.h>
#include <complex.h>
__attribute__((noinline)) float a7(float _Complex z, float _Complex w) { float _Complex r = z + w; return crealf(r); }
__attribute__((noinline)) float a8(float _Complex z, float _Complex w) { float _Complex r = z + w; r *= w; return crealf(r); }
__attribute__((noinline)) float p1(float x) { return x; }
__attribute__((noinline)) float p3(double d) { return p1(d); }
__attribute__((noinline)) float p4(int n) { return p1(n); }
int main(void) {
    float _Complex z = 3.0f + 4.0f * I, w = 1.0f + 2.0f * I;
    volatile double dd = 16777217.0;
    volatile int n1 = 16777217;
    int bad = 0;
    if (a7(z, w) != 4.0f) { printf("a7 %g\n", a7(z, w)); bad = 1; }
    if (a8(z, w) != -8.0f) { printf("a8 %g\n", a8(z, w)); bad = 1; }
    if (p3(dd) != 16777216.0f) { printf("p3 %g\n", (double)p3(dd)); bad = 1; }
    if (p4(n1) != 16777216.0f) { printf("p4 %g\n", (double)p4(n1)); bad = 1; }
    printf(bad ? "FAIL\n" : "ok\n");
    return bad;
}
