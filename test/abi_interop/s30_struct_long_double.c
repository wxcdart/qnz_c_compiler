/* ABI interop: s30 struct-by-value long double members (Sprint 527).
 * SysV: a struct containing long double is MEMORY class; the object
 * travels in stack slots / via sret with true 80-bit x87 members.
 * ZeroCC's internal model keeps a double-width value in the low half
 * of each 16-byte LD slot, so the boundary copy must convert.
 * Cross-TU both directions, param and return, incl. _Complex long
 * double, LD array, and nested-struct members.
 * flags: none
 * expect: gcsld=11.5
 * expect: zcsld=11.5
 * expect: gcsld2=22.5
 * expect: zcsld2=22.5
 * expect: gcscd=38.0
 * expect: zcscd=38.0
 * expect: gcsarr=12.0
 * expect: zcsarr=12.0
 * expect: gcsnest=48.0
 * expect: zcsnest=48.0
 * expect: gcmk=9.5/60
 * expect: zcmk=9.5/60
 * expect: gcmk2=70/10.5
 * expect: zcmk2=70/10.5
 * expect: gcsone=12.5
 * expect: zcsone=12.5
 * expect: gcmkone=13.5
 * expect: zcmkone=13.5
 * expect: gcsum7=39.5
 * expect: zcsum7=39.5
 */
#include <stdio.h>
struct SLD  { long double x; int n; };
struct SLD2 { int n; long double x; };
struct SCD  { _Complex long double z; int n; };
struct SARR { long double a[2]; };
struct SNEST { struct SLD inner; double d; };
struct SONE { long double x; };

long double gc_sum_sld(struct SLD);
long double zc_sum_sld(struct SLD);
long double gc_sum_sld2(struct SLD2);
long double zc_sum_sld2(struct SLD2);
long double gc_sum_scd(struct SCD);
long double zc_sum_scd(struct SCD);
long double gc_sum_sarr(struct SARR);
long double zc_sum_sarr(struct SARR);
long double gc_sum_snest(struct SNEST);
long double zc_sum_snest(struct SNEST);
struct SLD gc_mk_sld(long double, int);
struct SLD zc_mk_sld(long double, int);
struct SLD2 gc_mk_sld2(int, long double);
struct SLD2 zc_mk_sld2(int, long double);
long double gc_sum_sone(struct SONE);
long double zc_sum_sone(struct SONE);
struct SONE gc_mk_sone(long double);
struct SONE zc_mk_sone(long double);
long double gc_sum7_sld(int,int,int,int,int,int,int,struct SLD);
long double zc_sum7_sld(int,int,int,int,int,int,int,struct SLD);

int main(void) {
    volatile long double v = 1.5L;
    struct SLD sld = { v + 8, 2 };
    struct SLD2 sld2 = { 20, v + 1 };
    struct SCD scd; __real__ scd.z = v + 28.5L; __imag__ scd.z = 4.0L; scd.n = 4;
    struct SARR sarr = { { v + 4, v + 5 } };
    struct SNEST snest = { { v + 38.5L, 3 }, 5.0 };
    printf("gcsld=%.1Lf\n", gc_sum_sld(sld));
    printf("zcsld=%.1Lf\n", zc_sum_sld(sld));
    printf("gcsld2=%.1Lf\n", gc_sum_sld2(sld2));
    printf("zcsld2=%.1Lf\n", zc_sum_sld2(sld2));
    printf("gcscd=%.1Lf\n", gc_sum_scd(scd));
    printf("zcscd=%.1Lf\n", zc_sum_scd(scd));
    printf("gcsarr=%.1Lf\n", gc_sum_sarr(sarr));
    printf("zcsarr=%.1Lf\n", zc_sum_sarr(sarr));
    printf("gcsnest=%.1Lf\n", gc_sum_snest(snest));
    printf("zcsnest=%.1Lf\n", zc_sum_snest(snest));
    struct SLD r = gc_mk_sld(v + 8, 60);
    printf("gcmk=%.1Lf/%d\n", r.x, r.n);
    r = zc_mk_sld(v + 8, 60);
    printf("zcmk=%.1Lf/%d\n", r.x, r.n);
    struct SLD2 r2 = gc_mk_sld2(70, v + 9);
    printf("gcmk2=%d/%.1Lf\n", r2.n, r2.x);
    r2 = zc_mk_sld2(70, v + 9);
    printf("zcmk2=%d/%.1Lf\n", r2.n, r2.x);
    struct SONE one = { v + 11 };
    printf("gcsone=%.1Lf\n", gc_sum_sone(one));
    printf("zcsone=%.1Lf\n", zc_sum_sone(one));
    struct SONE r3 = gc_mk_sone(v + 12);
    printf("gcmkone=%.1Lf\n", r3.x);
    r3 = zc_mk_sone(v + 12);
    printf("zcmkone=%.1Lf\n", r3.x);
    /* align-16 MEMORY arg after an odd stack slot */
    printf("gcsum7=%.1Lf\n", gc_sum7_sld(1,2,3,4,5,6,7,sld));
    printf("zcsum7=%.1Lf\n", zc_sum7_sld(1,2,3,4,5,6,7,sld));
    return 0;
}
