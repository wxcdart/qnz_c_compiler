/* Float/double _Complex compound literals and part access (Sprint 973).
 * `(double _Complex){3}` evaluated to 0+0i and
 * `__real__((double _Complex){7})` segfaulted: the compound-literal
 * lowering returned the real half's bits as a GPR value while every
 * complex consumer expects the address-form object. A declaration
 * initialized from a distinct compound literal was also dropped
 * (assumed to be the in-place brace initializer), and a global /
 * static / const complex initialized from a compound literal was
 * rejected by the constant folder. */
#include <complex.h>
#include <stdio.h>

static double _Complex g = (double _Complex){11};
const float _Complex cg = (float _Complex){12};
static long double _Complex gl = (long double _Complex){13};

struct S { double _Complex m; int t; };

static double _Complex retc(void) { return (double _Complex){21}; }
static float _Complex retf(void) { return (float _Complex){22}; }
static double take(double _Complex c) { return creal(c) + cimag(c); }

int main(void)
{
    int ok = 1;

    /* Declaration, assignment and brace-wrapped forms. */
    double _Complex d = (double _Complex){3};
    ok &= creal(d) == 3 && cimag(d) == 0;
    float _Complex f = (float _Complex){4};
    ok &= crealf(f) == 4 && cimagf(f) == 0;
    long double _Complex ld = (long double _Complex){5};
    ok &= creall(ld) == 5 && cimagl(ld) == 0;
    double _Complex e;
    e = (double _Complex){6};
    ok &= creal(e) == 6 && cimag(e) == 0;
    double _Complex b = {(double _Complex){7}};
    ok &= creal(b) == 7 && cimag(b) == 0;
    double _Complex cx = (double _Complex){1 + 2 * I};
    ok &= creal(cx) == 1 && cimag(cx) == 2;
    double _Complex nested = (double _Complex){{8}};
    ok &= creal(nested) == 8 && cimag(nested) == 0;
    double _Complex empty = (double _Complex){};
    ok &= creal(empty) == 0 && cimag(empty) == 0;

    /* Part access on the literal itself, and part assignment. */
    ok &= __real__((double _Complex){7}) == 7;
    ok &= __imag__((double _Complex){7}) == 0;
    ok &= __real__((float _Complex){8}) == 8;
    ok &= __imag__((long double _Complex){9}) == 0;
    __real__((double _Complex){7}) = 99;
    __imag__((float _Complex){7}) += 1;
    __real__(d) += 10;
    __imag__(d) = 2;
    __imag__(d) *= 3;
    ok &= creal(d) == 13 && cimag(d) == 6;
    ok &= ++__real__(d) == 14;

    /* Struct member, array element, argument and return. */
    struct S s;
    s.m = (double _Complex){31};
    s.t = 5;
    struct S s2 = {(double _Complex){32}, 6};
    ok &= creal(s.m) == 31 && s.t == 5 && creal(s2.m) == 32 && s2.t == 6;
    double _Complex a[2] = {(double _Complex){41}, (double _Complex){42}};
    a[0] = (double _Complex){43};
    ok &= creal(a[0]) == 43 && creal(a[1]) == 42;
    ok &= creal(retc()) == 21 && crealf(retf()) == 22;
    ok &= take((double _Complex){51}) == 51;

    /* Global, const, static-local and static-literal initializers. */
    ok &= creal(g) == 11 && crealf(cg) == 12 && creall(gl) == 13;
    static double _Complex st = (double _Complex){98};
    const double _Complex lc = (double _Complex){99};
    ok &= creal(st) == 98 && creal(lc) == 99;
    ok &= creal((static double _Complex){100}) == 100;
    ok &= (static double){102} == 102;

    /* Address-of, arithmetic, cast, ternary and comparison. */
    double _Complex *p = &(double _Complex){61};
    ok &= creal(*p) == 61 && __real__(*p) == 61;
    ok &= creal((double _Complex){71} + 1) == 72;
    ok &= creal((double _Complex){72} * (double _Complex){2}) == 144;
    ok &= creal(-(double _Complex){73}) == -73;
    ok &= (double)(double _Complex){81} == 81;
    ok &= creal((double _Complex)(float _Complex){82}) == 82;
    ok &= creal(1 ? (double _Complex){91} : (double _Complex){92}) == 91;
    ok &= ((double _Complex){3} == (double _Complex){3});
    ok &= !(double _Complex){0};

    /* Integer complex literal. */
    int _Complex ic = (int _Complex){101};
    ok &= __real__(ic) == 101 && __imag__(ic) == 0;
    ok &= __real__((int _Complex){102}) == 102;

    printf("d=%.0f,%.0f g=%.0f ok=%d\n", creal(d), cimag(d), creal(g), ok);
    return ok ? 0 : 1;
}
