/* Sprint 1282: one-word float/double records take FP registers on x86-64,
 * including variadic arguments and nested functions called through pointers. */
#include <stdarg.h>
typedef struct { float x, y; } V2;
typedef struct { double d; } D1;
typedef struct { float f; } F1;

__attribute__((noinline)) static V2 mkv(float a, float b) { V2 v = { a, b }; return v; }
__attribute__((noinline)) static D1 mkd(double d) { D1 v = { d }; return v; }

static double sum(V2 a, ...) {
    va_list ap; va_start(ap, a); double s = a.x + 2 * a.y;
    for (int i = 0; i < 6; i++) {
        V2 v = va_arg(ap, V2); D1 d = va_arg(ap, D1); int k = va_arg(ap, int);
        s = s * 2 + v.x + 3 * v.y + 5 * d.d + 7 * k;
    }
    va_end(ap); return s;
}

int main(void) {
    int cap = 1000;
    int f(V2 a, int i, D1 b, int j, F1 c) { return (int)(a.x + 10 * a.y + 100 * b.d + c.f) + i * 3 + j * 5 + cap; }
    int g(int i, V2 a, V2 b, V2 c, V2 d, V2 e, V2 h, V2 k, V2 l, V2 m, int j) {
        return i + (int)(a.x + b.y + c.x + d.y + e.x + h.y + k.x + l.y + m.x + 2 * m.y) * 10 + j * 100000 + cap; }
    int (*fp)(V2, int, D1, int, F1) = f;
    int (*gp)(int, V2, V2, V2, V2, V2, V2, V2, V2, V2, int) = g;
    V2 (*mp)(float, float) = mkv;
    V2 v = mkv(1, 2), w = mp(3, 4); D1 d = mkd(3); F1 c = { 4 };
    if (w.x != 3 || w.y != 4) return 1;
#ifndef __riscv /* open: RISC-V nested functions taking these records */
    if (f(v, 4, d, 5, c) != 1362 || fp(v, 4, d, 5, c) != 1362) return 2;
    if (g(7, v, v, v, v, v, v, v, v, v, 9) != gp(7, v, v, v, v, v, v, v, v, v, 9)) return 3;
    if (g(7, v, v, v, v, v, v, v, v, v, 9) != 901177) return 4;
#else
    (void)fp; (void)gp; (void)c; (void)f; (void)g;
#endif
    double s = sum(v, v, d, 1, w, d, 2, v, d, 3, w, d, 4, v, d, 5, w, d, 6);
    if (s != 2714) return 5;
    return 0;
}
