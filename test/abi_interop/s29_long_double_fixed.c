/* ABI interop: s29 fixed-argument long double (Sprint 526).
 * SysV: fixed long double parameters are memory class - 80-bit x87
 * in 16-byte-aligned stack slots, never the FP register stream.
 * _Complex long double is a 32-byte stack object. Cross-TU both
 * directions (zerocc caller -> gcc callee, gcc caller -> zerocc
 * callee), including mixed int/double/long-double parameter lists
 * where stack-slot alignment pads matter.
 * flags: none
 * expect: gc1=3.5
 * expect: zc1=3.5
 * expect: gc3=9.5
 * expect: zc3=9.5
 * expect: gcmix=36.0
 * expect: zcmix=36.0
 * expect: gccx=4.0+4.0i
 * expect: zccx=4.0+4.0i
 * expect: gcret=2.5
 * expect: zcret=2.5
 */
#include <stdio.h>
long double gc_ld1(long double);
long double zc_ld1(long double);
long double gc_ld3(long double, long double, long double);
long double zc_ld3(long double, long double, long double);
long double gc_ldmix(int, double, long double, int, double, long double);
long double zc_ldmix(int, double, long double, int, double, long double);
_Complex long double gc_ldcx(_Complex long double, long double);
_Complex long double zc_ldcx(_Complex long double, long double);
long double gc_ldret(long double);
long double zc_ldret(long double);
int main(void) {
    volatile long double v = 1.5L;
    volatile _Complex long double z; __real__ z = 3.0L; __imag__ z = 4.0L;
    printf("gc1=%.1Lf\n", gc_ld1(v + 2));
    printf("zc1=%.1Lf\n", zc_ld1(v + 2));
    printf("gc3=%.1Lf\n", gc_ld3(v, v + 1, v + 4));
    printf("zc3=%.1Lf\n", zc_ld3(v, v + 1, v + 4));
    printf("gcmix=%.1Lf\n", gc_ldmix(10, 0.5, v, 20, 1.5, v + 1));
    printf("zcmix=%.1Lf\n", zc_ldmix(10, 0.5, v, 20, 1.5, v + 1));
    _Complex long double r = gc_ldcx(z, v - 0.5L);
    printf("gccx=%.1Lf+%.1Lfi\n", __real__ r, __imag__ r);
    r = zc_ldcx(z, v - 0.5L);
    printf("zccx=%.1Lf+%.1Lfi\n", __real__ r, __imag__ r);
    printf("gcret=%.1Lf\n", gc_ldret(v + 1));
    printf("zcret=%.1Lf\n", zc_ldret(v + 1));
    return 0;
}
