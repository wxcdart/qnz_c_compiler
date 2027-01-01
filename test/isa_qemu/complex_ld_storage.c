/* _Complex long double object layout: both parts are stored as real long
 * double values, so static data, parameters, returns and va_arg agree
 * with code that reads the parts directly (Sprint 1568). */
#include <stdarg.h>
#include <stdio.h>
typedef long double _Complex CL;
struct W { int k; CL v; };
struct S { long double a, b; };
volatile long double lv = 1.25L;
static CL g[3] = { -6.0L, 5.0L + 6.0iL, __builtin_complex(1.5L, -2.5L) };
static void put(const char *n, CL z) {
    const long double *p = (const long double *)&z;
    printf("%s %g %g\n", n, (double)p[0], (double)p[1]);
}
static CL second(CL a, CL b) { (void)a; return b; }
/* Called through a pointer: this checks the call ABI, not inlining. */
static CL (*volatile pick)(CL, CL) = second;
static void many(CL a, CL b, CL c, CL d, double f, CL e) {
    put("a", a); put("b", b); put("c", c); put("d", d);
    printf("f %g\n", f); put("e", e);
}
static void var(int n, ...) {
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n; i++) put("var", va_arg(ap, CL));
    va_end(ap);
}
static struct W grow(struct W w) { w.v = w.v * 2; w.k++; return w; }
int main(void) {
    CL t, b = (CL){lv};
    __real__ t = lv;
    __imag__ t = 2;
    for (int i = 0; i < 3; i++) put("static", g[i]);
    put("literal", b);
    put("sum", t + b);
    put("neg", -t);
    CL m = t * t;
    put("mul", m);
    put("div", m / t);
    m += b; m *= t; m = m + lv; m = 2.0 * m;
    put("compound", m);
    put("ret", pick(b, t));
    many(t, b, m, g[1], 0.5, g[2]);
    var(5, t, b, m, g[1], g[2]);
    struct W w = { 1, t };
    w = grow(w);
    printf("w %d\n", w.k);
    put("member", w.v);
    struct S s = { t, b };
    long double arr[] = { t };
    printf("agg %g %g %g\n", (double)s.a, (double)s.b, (double)arr[0]);
    printf("cmp %d %d %d\n", t == t, t != b, (int)sizeof(CL) == 2 * (int)sizeof(long double));
    return 0;
}
