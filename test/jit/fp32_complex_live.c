/* A float value kept live across a second complex product must survive:
 * the machine-code emitter used xmm7 (an allocatable register) as hidden
 * scratch for float stores and non-commutative ops, clobbering a live temp.
 */
#include <stdio.h>
#include <complex.h>
__attribute__((noinline)) float a1(float _Complex z) { return crealf(z * z) + 1.0f; }
__attribute__((noinline)) float a2(float _Complex z) { return crealf(z * z) + cimagf(z * z); }
__attribute__((noinline)) float a3(float _Complex z, float _Complex w) { return crealf(z * w) + cimagf(w * z); }
__attribute__((noinline)) float a4(float _Complex z, float _Complex w) { return crealf(z * w) + crealf(w * z); }
__attribute__((noinline)) float a5(float _Complex z, float _Complex w) { return cimagf(z * w) + cimagf(w * z); }
__attribute__((noinline)) float a6(float _Complex z, float _Complex w) { return crealf(z * w) * 100.0f + cimagf(w * z); }
__attribute__((noinline)) double a9(double _Complex z) { return creal(z * z) + cimag(z * z); }
int main(void) {
    float _Complex z = 3.0f + 4.0f * I, w = 1.0f + 2.0f * I;
    double _Complex zd = 3.0 + 4.0 * I;
    int bad = 0;
    if (a1(z) != -6.0f) { printf("a1 %g\n", a1(z)); bad = 1; }
    if (a2(z) != 17.0f) { printf("a2 %g\n", a2(z)); bad = 1; }
    if (a3(z, w) != 5.0f) { printf("a3 %g\n", a3(z, w)); bad = 1; }
    if (a4(z, w) != -10.0f) { printf("a4 %g\n", a4(z, w)); bad = 1; }
    if (a5(z, w) != 20.0f) { printf("a5 %g\n", a5(z, w)); bad = 1; }
    if (a6(z, w) != -490.0f) { printf("a6 %g\n", a6(z, w)); bad = 1; }
    if (a9(zd) != 17.0) { printf("a9 %g\n", a9(zd)); bad = 1; }
    printf(bad ? "FAIL\n" : "ok\n");
    return bad;
}
