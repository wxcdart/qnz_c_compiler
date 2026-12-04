/* Scalar float arithmetic must round to single precision after every operation
 * (C semantics, same as gcc), not be carried in double across a chain. */
#include <stdio.h>
__attribute__((noinline)) float f1(float a, float b, float c) { return a * b + c; }
__attribute__((noinline)) float f2(float a, float b, float c) { float t = a * b; return t + c; }
__attribute__((noinline)) float f3(float a, float b, float c) { return (a * b + c) * 1.0f; }
__attribute__((noinline)) float f4(float a, float b) { return a + b - a; }
__attribute__((noinline)) float f5(float x, float a, float b) { x += a * b; return x; }
__attribute__((noinline)) float f6(float a, float b, float c) { return (a - b) * c + (a - b) * c; }
__attribute__((noinline)) double f7(float a, float b, float c) { return (double)(a * b + c); }
__attribute__((noinline)) double f8(float a, float b, double c) { return a * b + c; } /* a*b is float, then widened */
int main(void) {
    volatile float a = 4097.0f, b = 4097.0f, c = -16785408.0f, big = 1e8f, one = 1.0f;
    int bad = 0;
    if (f1(a, b, c) != 0.0f) { printf("f1 %g\n", f1(a, b, c)); bad = 1; }
    if (f2(a, b, c) != 0.0f) { printf("f2\n"); bad = 1; }
    if (f3(a, b, c) != 0.0f) { printf("f3\n"); bad = 1; }
    if (f4(big, one) != 0.0f) { printf("f4 %g\n", f4(big, one)); bad = 1; }
    if (f5(c, a, b) != 0.0f) { printf("f5 %g\n", f5(c, a, b)); bad = 1; }
    if (f6(big, one, one) != 2e8f) { printf("f6 %g\n", f6(big, one, one)); bad = 1; }
    if (f7(a, b, c) != 0.0) { printf("f7\n"); bad = 1; }
    if (f8(a, b, 0.0) != 16785408.0) { printf("f8 %g\n", f8(a, b, 0.0)); bad = 1; }
    float s = 0.0f;
    for (int i = 0; i < 10; i++) s += 0.1f;
    if (s != 1.00000012f) { printf("sum %.9g\n", s); bad = 1; }
    printf(bad ? "FAIL\n" : "ok\n");
    return bad;
}
