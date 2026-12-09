/* 5-8 byte struct copy and return paths (a value temp holds one word on
 * 32-bit targets, so both words must be copied explicitly). By-value
 * parameters are covered by 24_struct_copy_matrix once they are fixed. */
#include <stdio.h>
typedef struct { int a, b; } S8;
typedef struct { short a, b, c; } S6;
S8 g = {1, 2};
S6 g6 = {3, 4, 5};
__attribute__((noinline)) S8 ret_g(void) { return g; }
__attribute__((noinline)) S8 ret_p(S8 *p) { return *p; }
__attribute__((noinline)) S8 ret_l(int x) { S8 l = {x, x + 1}; return l; }
__attribute__((noinline)) S6 ret_g6(void) { return g6; }
__attribute__((noinline)) S6 ret_p6(S6 *p) { return *p; }
int main(void) {
    S8 l = {5, 6};
    S8 a = l;
    S8 b = g;
    S8 *p = &g;
    S8 c = *p;
    S8 d;
    d = l;
    S8 e;
    e = *p;
    g = l;
    S8 r = ret_g();
    S8 q = ret_p(&l);
    S8 m = ret_l(9);
    printf("%d %d | %d %d | %d %d | %d %d | %d %d\n", a.a, a.b, b.a, b.b, c.a, c.b, d.a, d.b, e.a, e.b);
    printf("%d %d | %d %d | %d %d\n", r.a, r.b, q.a, q.b, m.a, m.b);
    S6 s6 = ret_g6();
    S6 t6 = ret_p6(&g6);
    S6 u6 = g6;
    printf("%d %d %d | %d %d %d | %d %d %d\n", s6.a, s6.b, s6.c, t6.a, t6.b, t6.c, u6.a, u6.b, u6.c);
    return 0;
}
