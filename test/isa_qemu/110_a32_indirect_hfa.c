/* Sprint 736: AArch32 indirect call with an HFA struct argument read
 * garbage. The indirect-call parameter types come from the pointee
 * TypeInfo, whose struct conversion drops the member list, so VFP
 * group placement never fired for the caller (direct calls use the
 * function table, which carries members). */
#include <stdio.h>

struct S2 { float x, y; };
typedef struct { double x, y, z; } D3;
typedef struct { float a, b, c, d; } F4;

__attribute__((noinline)) static double g1(struct S2 s, int i, float f) {
    return s.x + s.y + i + f;
}
__attribute__((noinline)) static double g2(float a, float b, D3 d, float e) {
    return a + b + d.x + d.y + d.z + e;
}
__attribute__((noinline)) static double g3(F4 q) {
    return q.a + q.b + q.c + q.d;
}

int main(void) {
    struct S2 s = {1.5f, 2.5f};
    D3 d = {10.5, 20.5, 30.5};
    F4 q = {1.5f, 2.5f, 3.5f, 4.5f};
    double (*volatile p1)(struct S2, int, float) = g1;
    double (*volatile p2)(float, float, D3, float) = g2;
    double (*volatile p3)(F4) = g3;
    printf("%g %g %g\n", p1(s, 3, 4.5f), p2(1.5f, 2.5f, d, 4.5f), p3(q));
    printf("%g %g %g\n", g1(s, 3, 4.5f), g2(1.5f, 2.5f, d, 4.5f), g3(q));
    return 0;
}
