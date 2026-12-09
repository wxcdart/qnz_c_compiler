/* Regression test (Sprint 449): a 9-16 byte struct/union whose FP
 * members are reached through an array member (struct { float f[3]; })
 * must classify its eightbytes the same way on the caller side
 * (semantic TypeInfo) and the callee side (ZeroCCType).  The TypeInfo
 * classifier only recognised scalar float/double fields, so the caller
 * sent the chunks in GPRs while the callee read XMM registers (and
 * vice versa for returns): f[0]/f[1] came back wrong. */

#include <stdarg.h>

struct F3 { float f[3]; };
struct F4 { float f[4]; };
struct D2 { double d[2]; };
struct F2I { float f[2]; int i; };
struct IF2 { int i; float f[2]; };
union U3 { float f[3]; int i[3]; };
struct Inner { float a, b; };
struct Nest { struct Inner in; float c; };
struct PF { float *p; float f; int i; };
static float gv = 9.5f;

__attribute__((noinline)) static struct F3 mk_f3(void) {
    struct F3 s = {{1.5f, 2.5f, 3.5f}};
    return s;
}
__attribute__((noinline)) static float use_f3(struct F3 s) {
    return s.f[0] * 100.0f + s.f[1] * 10.0f + s.f[2];
}
__attribute__((noinline)) static struct F4 mk_f4(void) {
    struct F4 s = {{1.5f, 2.5f, 3.5f, 4.5f}};
    return s;
}
__attribute__((noinline)) static float use_f4(struct F4 s) {
    return s.f[0] * 1000.0f + s.f[1] * 100.0f + s.f[2] * 10.0f + s.f[3];
}
__attribute__((noinline)) static struct D2 mk_d2(void) {
    struct D2 s = {{1.5, 2.5}};
    return s;
}
__attribute__((noinline)) static double use_d2(struct D2 s) {
    return s.d[0] * 10.0 + s.d[1];
}
__attribute__((noinline)) static struct F2I mk_f2i(void) {
    struct F2I s = {{1.5f, 2.5f}, 30};
    return s;
}
__attribute__((noinline)) static float use_f2i(struct F2I s) {
    return s.f[0] * 100.0f + s.f[1] * 10.0f + (float)s.i;
}
__attribute__((noinline)) static struct IF2 mk_if2(void) {
    struct IF2 s = {10, {2.5f, 3.5f}};
    return s;
}
__attribute__((noinline)) static float use_if2(struct IF2 s) {
    return (float)s.i * 10.0f + s.f[0] * 10.0f + s.f[1];
}
__attribute__((noinline)) static union U3 mk_u3(void) {
    union U3 s;
    s.f[0] = 1.5f; s.f[1] = 2.5f; s.f[2] = 3.5f;
    return s;
}
__attribute__((noinline)) static float use_u3(union U3 s) {
    return s.f[0] * 100.0f + s.f[1] * 10.0f + s.f[2];
}
__attribute__((noinline)) static struct Nest mk_nest(void) {
    struct Nest s = {{1.5f, 2.5f}, 3.5f};
    return s;
}
__attribute__((noinline)) static float use_nest(struct Nest s) {
    return s.in.a * 100.0f + s.in.b * 10.0f + s.c;
}
__attribute__((noinline)) static struct PF mk_pf(void) {
    struct PF s = {&gv, 2.5f, 30};
    return s;
}
__attribute__((noinline)) static float use_pf(struct PF s) {
    return *s.p + s.f + (float)s.i;
}
__attribute__((noinline)) static float va_f3(int n, ...) {
    va_list ap;
    va_start(ap, n);
    struct F3 s = va_arg(ap, struct F3);
    va_end(ap);
    return s.f[0] * 100.0f + s.f[1] * 10.0f + s.f[2];
}

int main(void) {
    struct F3 a = mk_f3();
    if (a.f[0] != 1.5f || a.f[1] != 2.5f || a.f[2] != 3.5f) return 1;
    struct F3 a2 = {{1.5f, 2.5f, 3.5f}};
    if (use_f3(a2) != 178.5f) return 2;
    if (use_f3(mk_f3()) != 178.5f) return 3;

    struct F4 b = mk_f4();
    if (b.f[0] != 1.5f || b.f[1] != 2.5f || b.f[2] != 3.5f || b.f[3] != 4.5f)
        return 4;
    struct F4 b2 = {{1.5f, 2.5f, 3.5f, 4.5f}};
    if (use_f4(b2) != 1789.5f) return 5;

    struct D2 c = mk_d2();
    if (c.d[0] != 1.5 || c.d[1] != 2.5) return 6;
    struct D2 c2 = {{1.5, 2.5}};
    if (use_d2(c2) != 17.5) return 7;

    struct F2I d = mk_f2i();
    if (d.f[0] != 1.5f || d.f[1] != 2.5f || d.i != 30) return 8;
    struct F2I d2 = {{1.5f, 2.5f}, 30};
    if (use_f2i(d2) != 205.0f) return 9;

    struct IF2 e = mk_if2();
    if (e.i != 10 || e.f[0] != 2.5f || e.f[1] != 3.5f) return 10;
    struct IF2 e2 = {10, {2.5f, 3.5f}};
    if (use_if2(e2) != 128.5f) return 11;

    union U3 f = mk_u3();
    if (f.f[0] != 1.5f || f.f[1] != 2.5f || f.f[2] != 3.5f) return 12;
    union U3 f2;
    f2.f[0] = 1.5f; f2.f[1] = 2.5f; f2.f[2] = 3.5f;
    if (use_u3(f2) != 178.5f) return 13;

    struct Nest g = mk_nest();
    if (g.in.a != 1.5f || g.in.b != 2.5f || g.c != 3.5f) return 14;
    struct Nest g2 = {{1.5f, 2.5f}, 3.5f};
    if (use_nest(g2) != 178.5f) return 15;

    struct PF h = mk_pf();
    if (*h.p != 9.5f || h.f != 2.5f || h.i != 30) return 16;
    struct PF h2 = {&gv, 2.5f, 30};
    if (use_pf(h2) != 42.0f) return 17;


    if (va_f3(1, a2) != 178.5f) return 18;

    return 0;
}
