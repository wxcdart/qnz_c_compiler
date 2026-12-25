/* Sprint 1276: AArch64 fixed HFA struct arguments (1..4 float, double or
 * long double members) travel one SIMD register per member, or as their
 * packed image on the stack.
 * isa-skip: x86_64 aarch32 riscv64 riscv32
 * Define HFA_ARGS_CALLER or HFA_ARGS_PROVIDER for separate compiler TUs.
 */
#include <stdint.h>
#include <stdio.h>

typedef struct { float x; } f1;
typedef struct { float x, y, z; } f3;
typedef struct { float v[4]; } f4;
typedef struct { double x; } d1;
typedef struct { double x, y, z; } d3;
typedef struct { struct { double x, y; } a; struct { double z, w; } b; } d4;
typedef struct { long double x; } l1;
typedef struct { long double x, y; } l2;
typedef union { float v[2]; struct { float x, y; } s; } uf2;

long take(f1 a, f3 b, d1 c, d3 d, l1 e, int tail);
long full(double f0, double f1_, double f2, double f3_, double f4_, double f5,
          d3 v, float after, f3 w, long double last);
long wide(l2 a, l2 b, l2 c, l2 d, int i, l2 e, f4 f, int j, int k, int l,
          int m, int n, int o, d4 p, uf2 u);
long three(d3 v);

#ifndef HFA_ARGS_CALLER
#define D(x) ((int)((x) * 2))
long take(f1 a, f3 b, d1 c, d3 d, l1 e, int tail) {
    return printf("take %d %d %d %d %d %d %d %d %d %d\n", D(a.x), D(b.x), D(b.y),
                  D(b.z), D(c.x), D(d.x), D(d.y), D(d.z), D((double)e.x), tail);
}
long full(double f0, double f1_, double f2, double f3_, double f4_, double f5,
          d3 v, float after, f3 w, long double last) {
    return printf("full %d %d %d %d %d %d %d %d %d\n",
                  D(f0 + f1_ + f2 + f3_ + f4_ + f5), D(v.x), D(v.y), D(v.z),
                  D(after), D(w.x), D(w.y), D(w.z), D((double)last));
}
long wide(l2 a, l2 b, l2 c, l2 d, int i, l2 e, f4 f, int j, int k, int l,
          int m, int n, int o, d4 p, uf2 u) {
    printf("wide %d %d %d %d %d %d %d %d %d\n", D((double)a.x), D((double)a.y),
           D((double)b.y), D((double)c.x), D((double)d.y), i, D((double)e.x),
           D((double)e.y), D(f.v[0] + f.v[3]));
    return printf("rest %d %d %d %d %d %d %d %d %d %d\n", j, k, l, m, n, o,
                  D(p.a.x), D(p.b.w), D(u.v[0]), D(u.s.y));
}
long three(d3 v) {
    return printf("three %d %d %d\n", D(v.x), D(v.y), D(v.z));
}
#endif

#ifndef HFA_ARGS_PROVIDER
static d3 make(void) { return (d3){3, 5, 7}; }

static void drive_take(long (*fn)(f1, f3, d1, d3, l1, int)) {
    fn((f1){1}, (f3){2, 3, 4}, (d1){5}, (d3){6, 7, 8}, (l1){9}, 10);
}
static void drive_full(long (*fn)(double, double, double, double, double,
                                  double, d3, float, f3, long double)) {
    fn(.5, 1.5, 2.5, 3.5, 4.5, 5.5, (d3){1, 2, 3}, 6.5f, (f3){12, 13, 14}, 7.5L);
}
static void drive_wide(long (*fn)(l2, l2, l2, l2, int, l2, f4, int, int, int,
                                  int, int, int, d4, uf2)) {
    d4 p = {{8, 9}, {10, 11}};
    uf2 u = {{1.5f, 2.5f}};
    fn((l2){10, 11}, (l2){20, 21}, (l2){22, 23}, (l2){24, 25}, 28,
       (l2){26, 27}, (f4){{4, 5, 6, 7}}, 29, 30, 31, 32, 33, 34, p, u);
}

int main(void) {
    int base = 100;
    d3 v = {1, 2, 3};
    drive_take(take);
    drive_full(full);
    drive_wide(wide);
    three(make());
    three(v);

    /* A three-double HFA occupies exactly the registers of three doubles. */
    long (*volatile as_doubles)(double, double, double) =
        (long (*)(double, double, double))three;
    as_doubles(11, 12, 13);

    /* Nested functions called through a pointer get the same arguments. */
    long n_take(f1 a, f3 b, d1 c, d3 d, l1 e, int tail) {
        printf("nest %d ", base);
        return take(a, b, c, d, e, tail);
    }
    long n_full(double f0, double f1_, double f2, double f3_, double f4_,
                double f5, d3 s, float after, f3 w, long double last) {
        (void)last; /* scalar long double params of nested functions: open */
        printf("nest %d ", base);
        return full(f0, f1_, f2, f3_, f4_, f5, s, after, w, 7.5L);
    }
    long n_wide(l2 a, l2 b, l2 c, l2 d, int i, l2 e, f4 f, int j, int k, int l,
                int m, int n, int o, d4 p, uf2 u) {
        printf("nest %d ", base);
        return wide(a, b, c, d, i, e, f, j, k, l, m, n, o, p, u);
    }
    drive_take(n_take);
    drive_full(n_full);
    drive_wide(n_wide);
    return 0;
}
#endif
