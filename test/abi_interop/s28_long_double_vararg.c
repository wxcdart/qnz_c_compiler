/* ABI interop: s28 long-double variadic arguments (Sprint 524).
 * SysV: long double is x87 80-bit in 16-byte stack slots, memory
 * class - never in the FP register stream. Expression arguments
 * (v + 1) must keep long-double type; va_arg must read the stack
 * overflow area. Cross-TU both directions (zerocc caller -> gcc
 * callee and gcc caller -> zerocc callee).
 * flags: none
 * expect: gc=7.5
 * expect: zc=7.5
 * expect: gcmix=36.0
 * expect: zcmix=36.0
 */
#include <stdio.h>
long double gc_ldsum(int, ...);
long double zc_ldsum(int, ...);
long double gc_ldmix(int, ...);
long double zc_ldmix(int, ...);
int main(void) {
    volatile long double v = 1.5L;
    printf("gc=%.1Lf\n", gc_ldsum(3, v, v + 1, v + 2));
    printf("zc=%.1Lf\n", zc_ldsum(3, v, v + 1, v + 2));
    printf("gcmix=%.1Lf\n", gc_ldmix(2, v, 0.5, 10, v + 1, 1.5, 20));
    printf("zcmix=%.1Lf\n", zc_ldmix(2, v, 0.5, 10, v + 1, 1.5, 20));
    return 0;
}
