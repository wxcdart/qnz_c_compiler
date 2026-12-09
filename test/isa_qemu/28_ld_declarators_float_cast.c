/* Sprint 445: every comma declarator of a long double declaration is a
 * long double (sizeof and stride), and a float narrowing of a constant
 * must survive other statements on 32-bit Arm. */
#include <stdio.h>
int main(void) {
    long double a = 3.25L, b[3] = {1.0L, 2.0L, 4.0L}, *p = &b[1], c;
    long double d, e[2];
    c = 5.5L;
    d = 1.0L; e[0] = 2.0L; e[1] = 3.0L;
    printf("%d %d %d %d %d %d\n", (int)sizeof(a), (int)sizeof(b), (int)sizeof(*p),
           (int)sizeof(c), (int)sizeof(d), (int)sizeof(e));
    printf("%d\n", (int)((char *)&b[2] - (char *)&b[0]) == 2 * (int)sizeof(long double));
    printf("%.1f %.1f %.1f %.1f\n", (double)b[2], (double)p[1], (double)c, (double)e[1]);
    double x = (double)(float)7.5;
    printf("%.3f\n", x);
    printf("%.3f\n", (double)(float)0.125);
    float f = 2.75f;
    printf("%.3f %.3f\n", (double)f, (double)(f * 2.0f));
    return 0;
}
