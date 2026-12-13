/* Sprint 527: struct long double members — same-compiler return,
 * LD array-member stride/init, struct copy, global init, and nested
 * functions capturing a long double local. Cross-TU boundary shapes
 * live in test/abi_interop/s30_struct_long_double*.c. */
#include <stdio.h>
#include <stdarg.h>
#include <complex.h>

struct SLD  { long double x; int n; };
struct SLD2 { int n; long double x; };
struct SCD  { _Complex long double z; int n; };
struct SARR { long double a[2]; };
struct SNEST { struct SLD inner; double d; };
struct SONE { long double x; };
union ULD { long double x; long l[2]; };
struct SCXA { _Complex long double z[2]; int n; };
struct SBF { unsigned a:3; long double x; unsigned b:5; };

static struct SLD mk_const(void) { struct SLD s; s.x = 9.5L; s.n = 60; return s; }
static struct SLD ident(struct SLD s) { return s; }
static struct SLD2 mk2(int n, long double x) { struct SLD2 s; s.n = n; s.x = x; return s; }
static long double arr_sum(struct SARR s) { return s.a[0] + s.a[1]; }
static long double nest_sum(struct SNEST s) { return s.inner.x + s.inner.n + s.d; }

static struct SLD g_sld = { 7.5L, 3 };
static struct SARR g_arr = { { 1.5L, 2.5L } };

/* Nested functions capturing a long double local (by-reference
 * capture; writes must be visible in the enclosing function), plus
 * captured-double write-back. Kept in its own function: struct-local
 * captures are a separate pre-existing breakage. */
static struct SONE mk_one(long double x) { struct SONE s; s.x = x; return s; }
static long double take_one(struct SONE s) { return s.x; }
static double vsum_sld(int n, ...) {
    va_list ap; va_start(ap, n); double sum = 0;
    for (int i = 0; i < n; i++) {
        struct SLD v = va_arg(ap, struct SLD);
        sum += (double)v.x + v.n;
    }
    va_end(ap); return sum;
}
static double vsum_one(int n, ...) {
    va_list ap; va_start(ap, n); double sum = 0;
    for (int i = 0; i < n; i++) {
        struct SONE v = va_arg(ap, struct SONE);
        sum += (double)v.x;
    }
    va_end(ap); return sum;
}

static void nest_test(void) {
    long double cap_ld = 100.5L;
    long double cap_ld2 = 0.5L;
    double cap_d = 1.5;
    int cap_i = 7;
    long double h(long double a) { return a * 2; }
    long double p(long double a) { return a + cap_i; }
    double q(double a) { return a + (double)cap_ld + (double)cap_ld2; }
    void bump(void) { cap_ld += 1.0L; cap_d = 2.5; }
    printf("nest h=%.2Lf p=%.2Lf q=%.2f\n", h(5.5L), p(5.5L), q(1.5));
    bump();
    printf("nest2 cap_ld=%.2Lf cap_d=%.2f q=%.2f\n", cap_ld, cap_d, q(1.5));
}

int main(void) {
    struct SLD r = mk_const();
    struct SLD in = { 3.5L, 5 };
    struct SLD r2 = ident(in);
    struct SLD2 r3 = mk2(70, 10.5L);
    struct SARR d = { { 5.5L, 6.5L } };
    struct SNEST nest = { { 4.5L, 2 }, 0.5 };
    struct SLD cp;
    cp = in;
    printf("mk=%.1Lf/%d ident=%.1Lf/%d mk2=%d/%.1Lf\n",
           r.x, r.n, r2.x, r2.n, r3.n, r3.x);
    printf("arr=%.1Lf/%.1Lf sum=%.1Lf nest=%.1Lf cp=%.1Lf/%d\n",
           d.a[0], d.a[1], arr_sum(d), nest_sum(nest), cp.x, cp.n);
    printf("glob=%.1Lf/%d garr=%.1Lf/%.1Lf\n",
           g_sld.x, g_sld.n, g_arr.a[0], g_arr.a[1]);

    struct SONE one = mk_one(10.5L);
    struct SLD aos[2] = { { 1.5L, 1 }, { 2.5L, 2 } };
    union ULD u; u.x = 4.5L;
    struct SCXA cxa; cxa.z[0] = 1.0L + 2.0L * I; cxa.z[1] = 3.0L + 4.0L * I; cxa.n = 9;
    struct SBF bf; bf.a = 5; bf.x = 6.5L; bf.b = 17;
    printf("one=%.1Lf/%.1Lf aos=%.1Lf/%.1Lf union=%.1Lf\n",
           one.x, take_one(one), aos[0].x, aos[1].x, u.x);
    printf("cxa=%.1Lf %.1Lf %.1Lf %.1Lf %d bf=%u %.1Lf %u\n",
           creall(cxa.z[0]), cimagl(cxa.z[0]), creall(cxa.z[1]),
           cimagl(cxa.z[1]), cxa.n, bf.a, bf.x, bf.b);
    printf("vsum=%.1f vone=%.1f\n", vsum_sld(2, in, cp),
           vsum_one(2, one, mk_one(20.5L)));
    nest_test();
    return 0;
}
