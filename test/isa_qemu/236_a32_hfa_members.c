/* AAPCS32 VFP: float array members, _Complex float members and long double
 * (binary64) members are homogeneous aggregate leaves. */
#include <stdio.h>
typedef struct { float a[2]; } Arr;
typedef struct { _Complex float z; } Cx;
typedef struct { long double a; } Ld;
typedef struct { double a; double b[2]; } Mix;
static float take(long p, Arr a, double y, Cx c, Ld l, Mix m, int w) {
    return p + a.a[0] * 10 + a.a[1] * 100 + (float)y + __real__ c.z * 1000 +
           __imag__ c.z * 10000 + (float)l.a * 3 + (float)(m.a + m.b[0] * 5 + m.b[1] * 7) + w;
}
static Arr mk(void) { Arr a = {{1.5f, 2.5f}}; return a; }
static Mix mm(void) { Mix m = {1, {2, 3}}; return m; }
int main(void) {
    Arr a = mk();
    Cx c;
    Ld l = {4};
    Mix m = mm();
    __real__ c.z = 1;
    __imag__ c.z = 2;
    float (*p)(long, Arr, double, Cx, Ld, Mix, int) = take;
    printf("%g %g\n", take(1, a, 2.5, c, l, m, 9), p(1, a, 2.5, c, l, m, 9));
    printf("%g %g %g\n", a.a[0], a.a[1], m.b[1]);
    return 0;
}
