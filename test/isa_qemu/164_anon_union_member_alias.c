/* Sprint 998 (all ISAs): anonymous-union members of a local struct alias each
 * other; SROA must not give overlapping members independent slots. */
#include <stdio.h>
#include <string.h>

struct A { union { int i; int j; float f; }; int t; };
struct B { union { long long ll; double d; }; int t; };
struct C { struct { int x; int y; }; union { int i; int j; }; };

int main(void) {
    struct A a; a.i = 41; a.t = 1;
    printf("j %d t %d\n", a.j, a.t);
    struct A b; b.j = 42; b.t = 2;
    printf("i %d\n", b.i);
    struct A c; c.i = 0x3f800000;
    printf("f %g i %x\n", (double)c.f, c.i);
    struct A d; d.i = 44; d.j = 45;
    printf("d i %d j %d\n", d.i, d.j);
    struct B e; e.d = 2.5; e.t = 3;
    printf("ll %llx d %g\n", (unsigned long long)e.ll, e.d);
    struct C g; g.x = 7; g.y = 8; g.i = 9;
    printf("x %d y %d j %d\n", g.x, g.y, g.j);
    return !(a.j == 41 && b.i == 42 && c.f == 1.0f && d.i == 45 &&
             e.ll == 0x4004000000000000LL && g.j == 9 && g.x == 7);
}
