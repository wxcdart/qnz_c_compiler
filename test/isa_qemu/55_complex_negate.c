/* Unary minus on a complex value negates both parts (it used to crash). */
#include <stdio.h>
#include <string.h>

static _Complex double gd = 5.0 + 7.0i, rd;
static _Complex float gf = 1.5f - 2.5fi;
static _Complex int gi = 100 - 20i;
static _Complex short gs = 3 - 4i;

static _Complex double neg(_Complex double v) { return -v; }

int main(void) {
    rd = -gd;
    printf("%g %g\n", __real__ rd, __imag__ rd);
    _Complex float lf = -gf;
    printf("%g %g\n", (double)__real__ lf, (double)__imag__ lf);
    _Complex int li = -gi;
    printf("%d %d\n", (int)__real__ li, (int)__imag__ li);
    _Complex short ls = -gs;
    printf("%d %d\n", (int)__real__ ls, (int)__imag__ ls);
    _Complex double z = 0.0 + 0.0i;
    _Complex double nz = -z;
    double r = __real__ nz, i = __imag__ nz;
    unsigned long long rb, ib;
    memcpy(&rb, &r, 8);
    memcpy(&ib, &i, 8);
    printf("%d %d\n", (int)(rb >> 63), (int)(ib >> 63));
    _Complex double dn = neg(-gd);
    printf("%g %g\n", __real__ dn, __imag__ dn);
    _Complex double init = -gd;
    printf("%g %g\n", __real__ init, __imag__ init);
    return 0;
}
