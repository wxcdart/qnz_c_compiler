/* long double: 8 bytes on 32-bit Arm (AAPCS, same as double), 16 elsewhere.
 * Compared against the reference gcc on every ISA. */
#include <stdio.h>
struct S { char a; long double b; char c; };
static long double f(long double x, long double y) { return x * y + 1.5L; }
int main(void) {
    long double a = 3.25L, b[3] = {1.0L, 2.0L, 4.0L};
    struct S s; s.a = 1; s.b = 2.5L; s.c = 3;
    long double *p = &b[1];
    printf("%d %d %d\n", (int)sizeof(long double), (int)__alignof__(long double), (int)sizeof(struct S));
    printf("%d\n", __SIZEOF_LONG_DOUBLE__ == (int)sizeof(long double));
    printf("%.3f %.3f %.3f %d\n", (double)f(a, *p), (double)s.b, (double)(a + b[2]), (int)(a > b[0]));
    printf("%d %d\n", (int)((char *)&s.b - (char *)&s), (int)((char *)&s.c - (char *)&s));
    return 0;
}
