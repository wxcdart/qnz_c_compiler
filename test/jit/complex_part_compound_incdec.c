/* GNU complex part-extractor compound assignment and ++/-- (Sprint 931).
 * __real__(c) op= x / __imag__(c) op= x and prefix ++/-- on a part used
 * to lower to nothing on x86-64 (the part lvalue was only claimed for
 * simple assignment), the value form returned garbage with a type-tag
 * leak, and postfix __imag__(c)++ -- which parses as __imag__((c)++),
 * so the real half increments and the old imaginary part is the value,
 * matching GCC -- segfaulted at -O0. Complex ++/-- on member, array
 * and deref lvalues was likewise a no-op, and value uses were rejected
 * semantically. Volatile inputs keep the runtime paths from folding. */
#include <complex.h>
#include <stdio.h>

volatile double vr = 1.0, vi = 2.0;
static _Complex double g = 1.0 + 2.0 * I;

struct S { _Complex double c; };

static int close_to(_Complex double z, double re, double im)
{
    double dr = creal(z) - re, di = cimag(z) - im;
    if (dr < 0) dr = -dr;
    if (di < 0) di = -di;
    return dr < 1e-9 && di < 1e-9;
}

int main(void)
{
    int ok = 1;

    /* Compound assignment, every operator, local double complex. */
    _Complex double c = vr + vi * I;    /* 1+2i */
    __real__(c) += 0.5;
    __imag__(c) *= 2.0;
    ok &= close_to(c, 1.5, 4.0);
    __real__(c) -= 0.5;
    __imag__(c) /= 2.0;
    ok &= close_to(c, 1.0, 2.0);

    /* Value form yields the stored part. */
    double r = (__real__(c) += 0.5);
    ok &= r == 1.5 && close_to(c, 1.5, 2.0);

    /* Simple assignment control (already worked). */
    __real__(c) = 5.0;
    __imag__(c) = 6.0;
    ok &= close_to(c, 5.0, 6.0);

    /* Float complex parts, value rounded to float. */
    _Complex float f = 1.5f + 2.0f * I;
    double fv = (__real__(f) += 0.1);
    __imag__(f) *= 2.0f;
    ok &= fv == (double)1.6f && crealf(f) == 1.6f && cimagf(f) == 4.0f;

    /* Global, member, array element, deref and volatile lvalues. */
    __real__(g) += 0.5;
    __imag__(g) *= 2.0;
    ok &= close_to(g, 1.5, 4.0);

    struct S s = { vr + vi * I };
    __real__(s.c) += 0.5;
    __imag__(s.c) *= 2.0;
    ok &= close_to(s.c, 1.5, 4.0);

    _Complex double a[2] = { 1.0 + 2.0 * I, 3.0 + 4.0 * I };
    __real__(a[1]) += 0.5;
    __imag__(a[1]) *= 2.0;
    ok &= close_to(a[0], 1.0, 2.0) && close_to(a[1], 3.5, 8.0);

    _Complex double h = vr + vi * I;
    _Complex double *p = &h;
    __real__(*p) += 0.5;
    __imag__(*p) *= 2.0;
    ok &= close_to(h, 1.5, 4.0);

    volatile _Complex double vc = vr + vi * I;
    __real__(vc) += 0.5;
    ok &= close_to(vc, 1.5, 2.0);

    /* Integer complex parts, including the integer-only operators. */
    _Complex int ic = 10 + 2 * I;
    __imag__(ic) += 5;
    __real__(ic) *= 3;
    ok &= __real__(ic) == 30 && __imag__(ic) == 7;
    __real__(ic) %= 7;
    __imag__(ic) <<= 2;
    ok &= __real__(ic) == 2 && __imag__(ic) == 28;

    /* Prefix ++/-- modify the named part and yield the new value. */
    _Complex double e = vr + vi * I;    /* 1+2i */
    double pv = ++__real__(e);
    ok &= pv == 2.0 && close_to(e, 2.0, 2.0);
    pv = --__imag__(e);
    ok &= pv == 1.0 && close_to(e, 2.0, 1.0);

    /* Parenthesized postfix modifies the named part, yields the old. */
    pv = (__imag__(e))++;
    ok &= pv == 1.0 && close_to(e, 2.0, 2.0);

    /* Unparenthesized postfix is __imag__((e)++): the real half
     * increments, the value is the old imaginary part (GCC). */
    _Complex double d = 10.0 + 2.0 * I;
    pv = __imag__(d)++;
    ok &= pv == 2.0 && close_to(d, 11.0, 2.0);
    pv = __real__(d)++;
    ok &= pv == 11.0 && close_to(d, 12.0, 2.0);

    /* Complex ++/-- value forms and non-ident lvalues. */
    _Complex double old = d++;
    ok &= close_to(old, 12.0, 2.0) && close_to(d, 13.0, 2.0);
    ++d;
    d--;
    ok &= close_to(d, 13.0, 2.0);

    struct S s2 = { 10.0 + 2.0 * I };
    s2.c++;
    _Complex double a2[2] = { 10.0 + 2.0 * I, 30.0 + 4.0 * I };
    a2[1]++;
    _Complex double h2 = 10.0 + 2.0 * I;
    _Complex double *p2 = &h2;
    (*p2)++;
    ok &= close_to(s2.c, 11.0, 2.0) && close_to(a2[1], 31.0, 4.0) &&
          close_to(h2, 11.0, 2.0);

    _Complex float ff = 10.0f + 2.0f * I;
    ff++;
    _Complex int ic2 = 10 + 2 * I;
    ic2++;
    ok &= crealf(ff) == 11.0f && cimagf(ff) == 2.0f &&
          __real__(ic2) == 11 && __imag__(ic2) == 2;

    printf("c=%.2f,%.2f g=%.2f,%.2f d=%.2f,%.2f ok=%d\n",
           creal(c), cimag(c), creal(g), cimag(g),
           creal(d), cimag(d), ok);
    return ok ? 0 : 1;
}
