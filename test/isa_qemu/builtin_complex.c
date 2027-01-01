/* Sprint 1566: __builtin_complex had no lowering for float, double and long
 * double parts, so it linked against a missing function. */
#include <stdio.h>
static double _Complex gz = __builtin_complex(1.0, -0.0);
static float _Complex gf = __builtin_complex(3.0f, 4.0f);
struct W { int a; double _Complex z; } gs[2] = { {1, __builtin_complex(7.0, 8.0)}, {2, __builtin_complex(9.0, 10.0)} };
static double _Complex ident(double _Complex z) { return z; }
volatile double v = 1.5; volatile float w = 2.5f; volatile long double lv = 1.25L;
static double part(double x, int *n) { ++*n; return x; }
int main(void) {
    double _Complex a = __builtin_complex((double)v, (double)v * 2);
    float _Complex b = __builtin_complex((float)w, (float)w);
    long double third = 1.0L / (long double)(v * 2);
    long double _Complex c = __builtin_complex((long double)lv, third);
    double inf = 1.0 / (v - 1.5), nan = (v - 1.5) / (v - 1.5);
    double _Complex d = __builtin_complex((double)v, inf), e = __builtin_complex(nan, (double)v);
    static double _Complex st = __builtin_complex(11.0, 12.0);
    int n = 0;
    double _Complex f = ident(__builtin_complex(part(1.0, &n), part(2.0, &n)));
    printf("%g %g %g %g %.12g %.12g\n", __real__ a, __imag__ a, (double)__real__ b, (double)__imag__ b, (double)__real__ c, (double)__imag__ c);
    printf("%d %g %d %g\n", __real__ d == v, __imag__ d, __real__ e != __real__ e, __imag__ e);
    printf("%g %g %d %g %g\n", __real__ gz, __imag__ gz, __builtin_signbit(__imag__ gz) != 0, (double)__real__ gf, (double)__imag__ gf);
    printf("%g %g %g %g %g %g %g %g %d\n", __real__ gs[0].z, __imag__ gs[0].z, __real__ gs[1].z, __imag__ gs[1].z, __real__ st, __imag__ st, __real__ f, __imag__ f, n);
    printf("%g\n", __imag__ __builtin_complex((double)v, __real__ a + 1));
    return 0;
}
