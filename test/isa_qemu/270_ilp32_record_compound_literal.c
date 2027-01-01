/* Sprint 1578: on riscv32, `return (struct S){...};` for a 5 to 8 byte record
 * returned only the first word. Also covers the other uses of such a literal. */
#include <stdarg.h>
#include <stdio.h>
typedef struct { int x, y; } P;
typedef struct { char c[7]; } S7;
typedef struct { short a, b, c; } S6;
typedef struct { float x, y; } F;
typedef union { long long ll; int w[2]; } U;
typedef struct { P p; int z; } Q;
#define N __attribute__((noinline))
N P r1(int a, int b) { return (P){a + 1, b - 2}; }
N P r3(P p) { return (P){p.y, p.x}; }
N S7 r7(char k) { return (S7){{k, k + 1, k + 2, k + 3, k + 4, k + 5, k + 6}}; }
N S6 r6(short k) { return (S6){k, k + 1, k + 2}; }
N F rf(float a, float b) { return (F){a, b}; }
N U ru(long long v) { return (U){v}; }
N P rt(int k) { return k ? (P){1, 2} : (P){3, 4}; }
N P rc(int k) { return (k++, (P){k, k + 1}); }
N P rm(void) { return (P){.y = 9}; }
N int take(P a, int k, P b) { return a.x * 1000 + a.y * 100 + k + b.x * 10 + b.y; }
N int va(int n, ...) { va_list ap; va_start(ap, n); P p = va_arg(ap, P); va_end(ap); return p.x * 10 + p.y; }
static P (*volatile fp)(int, int) = r1;
int main(void) {
    P a = r1(-1, 3), b = r3((P){5, 6}), c = rt(1), d = rt(0), e = rc(4), f = rm(), g, h = fp(7, 9), i;
    S7 s7 = r7('a'); S6 s6 = r6(10); F q = rf(2, 3); U u = ru(0x123456789LL);
    Q w; w.p = (P){21, 22}; w.z = 23; g = (P){31, 32}; i = (g = (P){41, 42});
    P arr[2] = {(P){51, 52}, (P){53, 54}}; P *pp = &(P){61, 62};
    printf("%d %d %d %d %d %d %d %d\n", a.x, a.y, b.x, b.y, c.x, c.y, d.x, d.y);
    printf("%d %d %d %d %d %d %d %d\n", e.x, e.y, f.x, f.y, h.x, h.y, i.x, i.y);
    printf("%.7s %d %d %d %g %g %d %d\n", s7.c, s6.a, s6.b, s6.c, q.x, q.y, u.w[0], u.w[1]);
    printf("%d %d %d %d %d %d %d %d %d\n", w.p.x, w.p.y, w.z, arr[0].y, arr[1].y, pp->x, pp->y,
           take((P){1, 2}, 3, (P){4, 5}), va(1, (P){7, 8}));
    printf("%d %d %d\n", ((P){71, 72}).y, r1(1, 2).y, rt(0).y);
    return 0;
}
