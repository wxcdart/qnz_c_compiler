/* Sprint 1280: a struct or union produced by a comma or statement expression
 * works wherever any other record value does (argument, initializer,
 * assignment, return, member access). Records over one register crashed or
 * failed to compile.
 */
#include <stdio.h>

typedef struct { long a, b, c; } S;
typedef struct { long a, b; } Q;
typedef struct { int a, b; } P;
typedef struct { double a, b; } D;
typedef struct { float a, b, c; } F;
typedef union { S s; long x; } U;

static S mk(long k) { S v = {k, k + 1, k + 2}; return v; }
static void ps(S s) { printf("%ld %ld %ld\n", s.a, s.b, s.c); }
static void pq(Q q) { printf("%ld %ld\n", q.a, q.b); }
static void pp(P q) { printf("%d %d\n", q.a, q.b); }
static void pd(D q) { printf("%d %d\n", (int)q.a, (int)q.b); }
static void pf(F q) { printf("%d %d %d\n", (int)q.a, (int)q.b, (int)q.c); }
static S r1(S w) { return (w.a++, w); }
static Q r2(Q q) { return ({ q.b += 1; q; }); }
static D r3(D d) { return ({ d; }); }
static S r4(void) { return ({ S t = mk(30); ({ t; }); }); }
static F r5(F f) { int c = 0; return (c++, f); }
#define ID(x) ({ __typeof__(x) t_ = (x); t_; })

int main(void) {
    S v = mk(1), w = mk(4);
    Q q = {1, 2};
    P p = {3, 4};
    D d = {5, 6};
    F f = {1, 2, 3};
    U u = {mk(8)};
    volatile S vs = mk(40);
    volatile int one = 1;
    int c = 0;
    ps((c++, v));
    pq((c++, q));
    pp((c++, p));
    pd((c++, d));
    ps(({ S t = mk(7); t; }));
    pq(({ q; }));
    pp(({ p; }));
    pd(({ d; }));
    S x = ({ mk(10); });
    ps(x);
    S y = (c++, w);
    ps(y);
    x = (c++, mk(20));
    ps(x);
    x = ({ w; });
    ps(x);
    printf("%ld %ld\n", ({ v; }).c, (c++, w).b);
    Q qq = ({ q; });
    pq(qq);
    ps(one ? ({ v; }) : w);
    ps(r1(v));
    pq(r2(q));
    pd(r3(d));
    ps(r4());
    pf(r5(f));
    ps(ID(v));
    U uu = ID(u);
    ps(uu.s);
    pf(ID(f));
    S l = (c++, vs);
    ps(l);
    printf("%ld %ld\n", ({ mk(9); }).b, (c++, mk(5)).c);
    for (int n = 0; n < 3; n++) {
        S m = ID(mk(n));
        printf("%ld ", m.c);
    }
    S arr[2];
    arr[1] = ({ v; });
    struct { S s; } h;
    h.s = (c++, w);
    printf("\n%ld %ld %d\n", arr[1].c, h.s.c, c);
    return 0;
}
