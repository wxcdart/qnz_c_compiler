/* Sprint 1277: AArch64 HFA results (1..4 float, double or long double
 * members) come back in v0..v3, on every return path and call form.
 * isa-skip: x86_64 aarch32 riscv64 riscv32
 * Define HFA_RET_CALLER or HFA_RET_PROVIDER for separate compiler TUs.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

typedef struct { float x; } f1;
typedef struct { float x, y; } f2;
typedef struct { float v[3]; } f3;
typedef struct { float a, b, c, d; } f4;
typedef struct { double x; } d1;
typedef struct { double x, y, z; } d3;
typedef struct { struct { double x, y; } a; struct { double z, w; } b; } d4;
typedef struct { long double x; } l1;
typedef struct { long double a, b, c, d; } l4;
typedef union { float v[2]; struct { float x, y; } s; } uf2;

f1 r_f1(void); f2 r_f2(void); f3 r_f3(void); f4 r_f4(int which);
d1 r_d1(void); d3 r_d3(int which); d4 r_d4(void); l1 r_l1(void); l4 r_l4(void);
uf2 r_uf2(void); d3 r_var(int n, ...); d3 r_fwd(void); f4 r_stat(void);

#ifndef HFA_RET_CALLER
static d3 gd = {4, 5, 6};
static f4 gf = {1, 2, 3, 4};
static d3 helper(double k) { d3 v = {k, k + 1, k + 2}; return v; }
f1 r_f1(void) { return (f1){1.5f}; }
f2 r_f2(void) { f2 v = {1, 2}; return v; }
f3 r_f3(void) { f3 v = {{3, 4, 5}}; return v; }
f4 r_f4(int which) {
    f4 local = {5, 6, 7, 8};
    f4 *p = &gf;
    if (which == 0) return gf;
    if (which == 1) return *p;
    return local;
}
d1 r_d1(void) { d1 v = {2.5}; return v; }
d3 r_d3(int which) {
    if (which == 0) return gd;
    if (which == 1) return helper(7);
    if (which == 2) return which ? gd : helper(0);
    return (d3){8, 9, 10};
}
d4 r_d4(void) { return (d4){{1, 2}, {3, 4}}; }
l1 r_l1(void) { return (l1){9.5L}; }
l4 r_l4(void) { l4 v = {1, 2, 3, 4}; return v; }
uf2 r_uf2(void) { uf2 v = {{6, 7}}; return v; }
d3 r_var(int n, ...) {
    va_list ap;
    va_start(ap, n);
    double a = va_arg(ap, double);
    va_end(ap);
    return (d3){a, n, a + n};
}
d3 r_fwd(void) { return r_d3(3); }
f4 r_stat(void) { static int calls; f4 v = {++calls, 2, 3, 4}; return v; }
#endif

#ifndef HFA_RET_PROVIDER
struct ops { d3 (*f)(int); f4 (*g)(int); l1 (*h)(void); };
static struct ops ops_table = {r_d3, r_f4, r_l1};
#define D(x) ((int)((double)(x) * 2))
static void show3(const char *tag, d3 v) { printf("%s %d %d %d\n", tag, D(v.x), D(v.y), D(v.z)); }
static void show4(const char *tag, f4 v) { printf("%s %d %d %d %d\n", tag, D(v.a), D(v.b), D(v.c), D(v.d)); }

int main(void) {
    int base = 100;
    f1 a = r_f1(); f2 b = r_f2(); f3 c = r_f3(); d1 d = r_d1();
    printf("small %d %d %d %d %d %d %d\n", D(a.x), D(b.x), D(b.y), D(c.v[0]),
           D(c.v[1]), D(c.v[2]), D(d.x));
    for (int i = 0; i < 3; i++) show4("f4", r_f4(i));
    for (int i = 0; i < 4; i++) show3("d3", r_d3(i));
    d4 e = r_d4(); l1 f = r_l1(); l4 g = r_l4(); uf2 u = r_uf2();
    printf("big %d %d %d %d %d %d %d %d %d %d %d\n", D(e.a.x), D(e.a.y), D(e.b.z),
           D(e.b.w), D(f.x), D(g.a), D(g.b), D(g.c), D(g.d), D(u.v[0]), D(u.s.y));
    printf("member %d %d %d\n", D(r_d3(0).y), D(r_f4(0).c), D(r_l4().d));
    show3("var", r_var(3, 1.5));
    show3("fwd", r_fwd());
    r_stat();
    show4("stat", r_stat());

    d3 (*volatile pd)(int) = r_d3;
    f4 (*volatile pf)(int) = r_f4;
    l1 (*volatile pl)(void) = r_l1;
    show3("ptr", pd(1));
    show4("ptr", pf(2));
    printf("ptr %d\n", D(pl().x));

    /* Calls through a struct member or a table entry. */
    struct ops *volatile op = &ops_table;
    d3 (*tab[2])(int) = {r_d3, r_d3};
    volatile int one = 1;
    show3("member-call", ops_table.f(1));
    show4("member-call", op->g(2));
    printf("member-call %d\n", D(op->h().x));
    show3("table-call", tab[one](0));

    /* Assigning through an array element keeps all three lanes. */
    d3 arr[2];
    arr[1] = r_d3(3);
    show3("arr", arr[1]);

    d3 n_d3(double k) { return (d3){k, k + base, k + 2}; }
    f2 n_f2(void) { return (f2){base, 1}; }
    l1 n_l1(void) { return (l1){base + 0.5L}; }
    show3("nest", n_d3(1));
    d3 (*volatile np)(double) = n_d3;
    f2 (*volatile nf)(void) = n_f2;
    l1 (*volatile nl)(void) = n_l1;
    show3("nestptr", np(2));
    printf("nestptr %d %d %d\n", D(nf().x), D(nf().y), D(nl().x));
    return 0;
}
#endif
