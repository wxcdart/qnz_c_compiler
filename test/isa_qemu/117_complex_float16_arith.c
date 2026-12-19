/* Sprint 753: _Complex _Float16 arithmetic. The half element kind is
 * TYPE_KIND_SHORT with is_half, so complex lowering treated the parts
 * as integer complex: raw half bits were sign-extended, integer
 * arithmetic ran on the bits, and construction from _Complex float
 * truncated the parts to int (2.5+3.5i stored bits 0002/0003).
 * Parts now convert through the double model on load/store, and a
 * _Complex _Float16 struct member records is_complex with doubled
 * size (the identifier-spelled element missed member_cx_scalar). */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

typedef _Complex _Float16 chalf;
typedef _Complex float cfloat;

static int fails;
static void chk(const char *what, chalf z, double re, double im) {
    double r = (double)__real__ z, i = (double)__imag__ z;
    if (r != re || i != im) {
        printf("FAIL %s got %g %g want %g %g\n", what, r, i, re, im);
        fails++;
    }
}

__attribute__((noinline)) static chalf ident(chalf z) { return z; }
__attribute__((noinline)) static double sum_parts(chalf z) {
    return (double)__real__ z + (double)__imag__ z;
}

struct Holder { chalf z; int x; };
static struct Holder gs;
static chalf glob;

int main(void) {
    chalf z = (_Float16)2.5f + (_Float16)3.5f * 1.0iF;
    chk("construct", z, 2.5, 3.5);
    uint16_t bits[2];
    memcpy(bits, &z, 4);
    if (bits[0] != 0x4100 || bits[1] != 0x4300) {
        printf("FAIL bits %04x %04x\n", bits[0], bits[1]);
        fails++;
    }
    if (sizeof(chalf) != 4) { printf("FAIL sizeof\n"); fails++; }

    chalf w = z;
    chk("copy", w, 2.5, 3.5);
    chk("add", z + w, 5.0, 7.0);
    chk("sub", z - w, 0.0, 0.0);
    chk("mul", z * w, -6.0, 17.5);
    chk("div", z / w, 1.0, 0.0);
    chk("neg", -z, -2.5, -3.5);
    chk("conj", ~z, 2.5, -3.5);
    chk("scalar-mul", z * 2, 5.0, 7.0);
    chk("scalar-add", z + 1, 3.5, 3.5);

    chalf a = z;
    a += w;
    chk("pluseq", a, 5.0, 7.0);
    a -= z;
    chk("minuseq", a, 2.5, 3.5);

    cfloat f = (cfloat)z;
    if (__real__ f != 2.5f || __imag__ f != 3.5f) {
        printf("FAIL castf %g %g\n", (double)__real__ f, (double)__imag__ f);
        fails++;
    }
    chk("castback", (chalf)f, 2.5, 3.5);
    chk("castdbl", (chalf)(_Complex double)z, 2.5, 3.5);

    chk("ret", ident(z), 2.5, 3.5);
    if (sum_parts(z) != 6.0) { printf("FAIL arg\n"); fails++; }

    glob = z;
    chk("glob", glob, 2.5, 3.5);
    chalf arr[2];
    arr[1] = z + w;
    chk("arr", arr[1], 5.0, 7.0);

    struct Holder s;
    s.x = 7;
    s.z = z;
    chk("member", s.z, 2.5, 3.5);
    if (s.x != 7) { printf("FAIL member x %d\n", s.x); fails++; }
    gs.z = z + w;
    chk("glob-member", gs.z, 5.0, 7.0);
    struct Holder s2 = { z, 9 };
    chk("member-init", s2.z, 2.5, 3.5);
    if (s2.x != 9) { printf("FAIL member-init x %d\n", s2.x); fails++; }
    struct Holder *p = &s;
    p->z = z + w;
    chk("ptr-member", s.z, 5.0, 7.0);

    chalf parts;
    __real__ parts = (_Float16)1.5f;
    __imag__ parts = (_Float16)4.5f;
    chk("parts", parts, 1.5, 4.5);
    __real__ parts += (_Float16)1.0f;
    chk("part-pluseq", parts, 2.5, 4.5);

    if (!(z == w) || (z != w) || !z) { printf("FAIL eq/truth\n"); fails++; }
    chalf zero = 0;
    if (zero || zero == z) { printf("FAIL zero truth\n"); fails++; }

    printf(fails ? "FAIL %d\n" : "ok\n", fails);
    return fails != 0;
}
