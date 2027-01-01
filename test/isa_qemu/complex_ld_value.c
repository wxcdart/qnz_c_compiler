/* _Complex long double read as a value: scalar initializers and
 * conditional arms (Sprint 1568). */
#include <stdio.h>
typedef long double _Complex CL;
volatile long double lv = 1.25L;
static CL mk(long double re) { CL r; __real__ r = re; __imag__ r = 3; return r; }
static void put(const char *n, CL z) {
    printf("%s %g %g\n", n, (double)__real__ z, (double)__imag__ z);
}
int main(void) {
    CL t = mk(lv), b = mk(7);
    long double x = t, y = t + t;
    printf("init %g %g\n", (double)x, (double)y);
    CL q;
    q = lv > 0 ? t : b; put("then", q);
    q = lv < 0 ? t : b; put("else", q);
    q = lv > 0 ? t + t : b; put("expr", q);
    q = lv < 0 ? t : 2.0; put("double-arm", q);
    q = lv < 0 ? t : lv; put("ld-arm", q);
    q = lv > 0 ? mk(9) : b; put("call-arm", q);
    double _Complex d = t;
    q = lv > 0 ? d : t; put("widen", q);
    d = lv > 0 ? t : b;
    printf("narrow %g %g\n", __real__ d, __imag__ d);
    int _Complex ic = 4;
    q = lv > 0 ? ic : t; put("int-arm", q);
    q = t ?: b; put("elvis", q);
    return 0;
}
