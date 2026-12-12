/* Index-LHS complex compound assignment (Sprint 522).
 * a[i] op= cx with a complex element (or a scalar element and a complex
 * RHS) must load the addressed element, do the math in the complex
 * domain, and store back to the same element, evaluating the LHS
 * address (index side effects) exactly once. The pre-fix lowering
 * dropped the loaded LHS (a[idx()] += cx stored cx), evaluated the
 * index twice on /=, stored zero, or segfaulted on *=. Volatile
 * inputs keep the runtime paths from folding away. */
#include <complex.h>
#include <stdio.h>

volatile double vr = 3.0, vi = 4.0;
static int calls = 0;
static int idx(void) { calls++; return 1; }

_Complex double ga[2] = {0, 6.0 + 8.0 * I};

static int close_to(_Complex double z, double re, double im)
{
    double dr = creal(z) - re, di = cimag(z) - im;
    if (dr < 0) dr = -dr;
    if (di < 0) di = -di;
    return dr < 1e-9 && di < 1e-9;
}

int main(void)
{
    _Complex double cx = vr + vi * I; /* 3+4i */
    int ok = 1;

    /* Plain literal index, each operator. */
    _Complex double a[2] = {1.0 + 0.0 * I, 6.0 + 8.0 * I};
    a[0] *= cx;                       /* 3+4i (pre-fix: segfault) */
    a[1] /= cx;                       /* 2+0i (pre-fix: 0, JIT segfault) */
    ok &= close_to(a[0], 3.0, 4.0);
    ok &= close_to(a[1], 2.0, 0.0);

    _Complex double b[2] = {0, 4.0 + 5.0 * I};
    b[1] -= cx;                       /* 1+1i (pre-fix: -cx, LHS dropped) */
    b[0] += cx;                       /* 3+4i */
    ok &= close_to(b[1], 1.0, 1.0);
    ok &= close_to(b[0], 3.0, 4.0);

    /* Side-effect index: evaluated exactly once, LHS not dropped. */
    _Complex double c[2] = {0, 1.0 + 1.0 * I};
    calls = 0;
    c[idx()] += cx;                   /* 4+5i, calls==1 */
    ok &= calls == 1 && close_to(c[1], 4.0, 5.0);

    _Complex double d[2] = {0, 6.0 + 8.0 * I};
    calls = 0;
    d[idx()] /= cx;                   /* 2+0i, calls==1 (pre-fix: 2, r=0) */
    ok &= calls == 1 && close_to(d[1], 2.0, 0.0);

    _Complex double e[2] = {1.0 + 0.0 * I, 0};
    int i = 0;
    e[i++] *= cx;                     /* e[0]=3+4i, i==1 */
    ok &= i == 1 && close_to(e[0], 3.0, 4.0);

    /* Pointer index and static/global arrays. */
    _Complex double pa[2] = {0, 6.0 + 8.0 * I};
    _Complex double *p = pa;
    p[1] /= cx;                       /* 2+0i (pre-fix: 0) */
    ok &= close_to(pa[1], 2.0, 0.0);

    static _Complex double sa[2] = {0, 4.0 + 5.0 * I};
    sa[1] -= cx;                      /* 1+1i */
    ok &= close_to(sa[1], 1.0, 1.0);

    ga[1] /= cx;                      /* 2+0i */
    ok &= close_to(ga[1], 2.0, 0.0);

    /* Complex array member: s.a[i] is a complex element, not a double
     * leaf (pre-fix the imaginary part was dropped). */
    struct SA { _Complex double a[2]; double d; } ms = {{0, 6.0 + 8.0 * I}, 2.5};
    ms.a[1] /= cx;                    /* 2+0i */
    ms.a[0] += cx;                    /* 3+4i */
    ok &= close_to(ms.a[1], 2.0, 0.0) && close_to(ms.a[0], 3.0, 4.0) &&
          ms.d == 2.5;

    /* Scalar element, complex RHS: math in complex domain, convert back. */
    double dd[2] = {10.0, 20.0};
    int j = 0;
    dd[j++] /= cx;                    /* real(10/(3+4i)) = 1.2, j==1 */
    ok &= j == 1 && dd[0] > 1.2 - 1e-9 && dd[0] < 1.2 + 1e-9;

    int ia[2] = {10, 20};
    ia[1] += cx;                      /* 23 */
    ia[0] *= cx;                      /* 30 */
    ok &= ia[1] == 23 && ia[0] == 30;

    /* Sibling LHS forms that were already correct (guards). */
    _Complex double loc = 6.0 + 8.0 * I;
    loc /= cx;
    struct S { _Complex double v; } s = {6.0 + 8.0 * I};
    s.v /= cx;
    _Complex double dv = 6.0 + 8.0 * I;
    _Complex double *dp = &dv;
    *dp /= cx;
    ok &= close_to(loc, 2.0, 0.0) && close_to(s.v, 2.0, 0.0) &&
          close_to(dv, 2.0, 0.0);

    ok &= close_to(ga[1], 2.0, 0.0) && dd[0] > 1.2 - 1e-9 &&
          dd[0] < 1.2 + 1e-9;
    printf("a=%.3f%+.3fi %.3f%+.3fi b=%.3f%+.3fi c=%.3f%+.3fi\n",
           creal(a[0]), cimag(a[0]), creal(a[1]), cimag(a[1]),
           creal(b[1]), cimag(b[1]), creal(c[1]), cimag(c[1]));
    printf("d=%.3f%+.3fi e=%.3f%+.3fi pa=%.3f%+.3fi sa=%.3f%+.3fi\n",
           creal(d[1]), cimag(d[1]), creal(e[0]), cimag(e[0]),
           creal(pa[1]), cimag(pa[1]), creal(sa[1]), cimag(sa[1]));
    printf("ga=%.3f%+.3fi dd=%.4f ia=%d %d ok=%d\n",
           creal(ga[1]), cimag(ga[1]), dd[0], ia[0], ia[1], ok);
    return ok ? 0 : 1;
}
