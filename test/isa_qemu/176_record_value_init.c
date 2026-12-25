/* Sprint 1278: a record value used as an element of a brace initializer
 * (call result, dereference, conditional, member, compound literal) fills the
 * whole element. Records over 8 bytes kept only their first word, and small
 * ones reached through a pointer were converted like their first member.
 */
#include <stdio.h>

typedef struct { long a, b, c; } L3;
typedef struct { double a, b, c; } D3;
typedef struct { double a, b; } D2;
typedef struct { int a, b, c; } I3;
typedef struct { int a; long b, c; } IL;
typedef struct { float a; int b; } FI;
typedef struct { int a, b; } II;
typedef struct { char a, b, c; } C3;
typedef struct { short a; char b; } SC;
typedef union { L3 s; long x; } U;

static L3 mk(long k) { L3 v = {k, k + 1, k + 2}; return v; }
static D3 md(double k) { D3 v = {k, k + 1, k + 2}; return v; }
static FI mf(void) { FI v = {3, 4}; return v; }
static void p3(L3 v) { printf("%ld %ld %ld\n", v.a, v.b, v.c); }
static void pd(D3 v) { printf("%d %d %d\n", (int)v.a, (int)v.b, (int)v.c); }

int main(void) {
    L3 v = mk(5), w = mk(9), *p = &w;
    volatile int one = 1;
    L3 (*volatile f)(long) = mk;
    struct { L3 s; int z; } h = {mk(1), 2};
    struct { L3 in; } o = {{1, 2, 3}};
    L3 a[] = {v, *p, one ? v : w, one ? mk(2) : mk(3), f(4), o.in,
              (L3){7, 8, 9}, mk(11), p[0], h.s, mk(12), [13] = mk(13)};
    for (int i = 0; i < 14; i++) p3(a[i]);
    p3(h.s);
    L3 b[2][2] = {{mk(1), mk(2)}, {mk(3), mk(4)}};
    p3(b[1][1]);
    struct { L3 q[2]; } e[2] = {{{mk(1), mk(2)}}, {{mk(3), mk(4)}}};
    p3(e[1].q[1]);
    L3 *cl = (L3[]){mk(21), mk(22)};
    p3(cl[1]);
    struct { int n; L3 s; } st[2] = {{1, mk(31)}, {2, mk(32)}};
    p3(st[1].s);
    U u[2] = {{mk(51)}, {mk(52)}};
    p3(u[1].s);
    struct { int z; L3 s[2]; } x = {3, {mk(40), mk(50)}};
    p3(x.s[0]);
    p3(x.s[1]);
    D3 d[2] = {md(10), md(20)};
    pd(d[0]);
    pd(d[1]);

    IL il = {1, 2, 3}, *ilp = &il;
    IL ila[2] = {*ilp, il};
    printf("%d %ld %d %ld\n", ila[0].a, ila[0].c, ila[1].a, ila[1].c);
    D2 dv = {1, 2}, *dp = &dv;
    I3 iv = {1, 2, 3}, *ip = &iv;
    D2 da[2] = {*dp, dv};
    I3 ia[2] = {*ip, *ip};
    printf("%d %d %d %d\n", (int)da[0].b, (int)da[1].b, ia[0].c, ia[1].c);

    FI fv = {1, 2}, *fp = &fv;
    II nv = {5, 6}, *np = &nv;
    C3 cv = {1, 2, 3}, *cp = &cv;
    SC sv = {7, 8}, *sp = &sv;
    FI fa[4] = {*fp, fv, mf(), {9, 10}};
    II na[2] = {*np, nv};
    C3 ca[3] = {*cp, cv, cp[0]};
    SC sa[2] = {sv, *sp};
    struct { int x; FI f; int y; } g = {1, *fp, 2};
    struct { FI f; II i; } k = {mf(), *np};
    for (int i = 0; i < 4; i++) printf("%d %d ", (int)fa[i].a, fa[i].b);
    printf("\n%d %d %d %d\n", na[0].a, na[0].b, na[1].a, na[1].b);
    for (int i = 0; i < 3; i++) printf("%d%d%d ", ca[i].a, ca[i].b, ca[i].c);
    printf("\n%d %d %d %d\n", sa[0].a, sa[0].b, sa[1].a, sa[1].b);
    printf("%d %d %d %d %d %d %d %d\n", g.x, (int)g.f.a, g.f.b, g.y,
           (int)k.f.a, k.f.b, k.i.a, k.i.b);
    return 0;
}
