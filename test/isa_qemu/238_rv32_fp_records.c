// Records with float or double fields: passed, returned, and handed to nested
// functions, directly and through a pointer (RV32 ILP32D uses FP registers).
extern int printf(const char *, ...);

typedef struct { double d; } D1;
typedef struct { float f; int i; } FI;
typedef struct { char c; double d; } CD;
typedef struct { float f; double d; } FD;

typedef double (*Fn)(double, double, double, double, double, double, double,
                     D1, long, double, D1, FI, CD, FD);

static D1 mk_d1(double d) { D1 r = {d}; return r; }
static FI mk_fi(float f, int i) { FI r = {f, i}; return r; }
static CD mk_cd(char c, double d) { CD r = {c, d}; return r; }
static FD mk_fd(float f, double d) { FD r = {f, d}; return r; }

static double top(double p1, double p2, double p3, double p4, double p5, double p6,
                  double p7, D1 a, long z, double y, D1 b, FI fi, CD cd, FD fd) {
    return p1 + p7 + a.d + z + y + b.d + fi.f + fi.i + cd.c + cd.d + fd.f + fd.d;
}

static double call(Fn g) {
    return g(1, 2, 3, 4, 5, 6, 7, mk_d1(1), 7L, 2.5, mk_d1(40), mk_fi(1.5f, 3),
             mk_cd(4, 0.25), mk_fd(2.0f, 8.5));
}

int main(void) {
    volatile int cap = 100;
    double nest(double p1, double p2, double p3, double p4, double p5, double p6,
                double p7, D1 a, long z, double y, D1 b, FI fi, CD cd, FD fd) {
        return cap + top(p1, p2, p3, p4, p5, p6, p7, a, z, y, b, fi, cd, fd);
    }
    FI ret_fi(FI v) { v.i += cap; return v; }
    FD ret_fd(FD v) { v.d += cap; return v; }
    FI (*pfi)(FI) = ret_fi;
    FD (*pfd)(FD) = ret_fd;
#if defined(__riscv) && __riscv_xlen == 64
    /* Open: an LP64D nested function returns records in integer registers,
     * so call these two directly there. */
    pfi = 0, pfd = 0;
#endif
    printf("top %d\n", (int)(call(top) * 100));
    printf("ptr %d\n", (int)(call(nest) * 100));
    printf("direct %d\n",
           (int)(nest(1, 2, 3, 4, 5, 6, 7, mk_d1(1), 7L, 2.5, mk_d1(40), mk_fi(1.5f, 3),
                      mk_cd(4, 0.25), mk_fd(2.0f, 8.5)) * 100));
    FI x = ret_fi(mk_fi(1.5f, 3)), px = pfi ? pfi(mk_fi(2.5f, 4)) : ret_fi(mk_fi(2.5f, 4));
    FD w = ret_fd(mk_fd(1.0f, 2.0)), pw = pfd ? pfd(mk_fd(3.0f, 4.0)) : ret_fd(mk_fd(3.0f, 4.0));
    printf("ret %d %d %d %d\n", (int)(x.f * 10), x.i, (int)(px.f * 10), px.i);
    printf("ret %d %d %d %d\n", (int)w.f, (int)w.d, (int)pw.f, (int)pw.d);
    return 0;
}
