/* ABI interop: s47 ms_abi functions keep xmm6-xmm15 (shared main, compiled by
 * BOTH compilers)
 * expect: busy 95 1
 * expect: leaf 95 1
 */
#include <stdio.h>
#define MS __attribute__((ms_abi))
MS double zc_busy(double);
MS double zc_leaf(double);
/* GCC-built: calls f with sentinels in xmm6-xmm15; 1 when all survive. */
int gc_keeps_xmm(double (__attribute__((ms_abi)) *f)(double), double arg, double *out);
int main(void) {
    double v = 0;
    int kept = gc_keeps_xmm(zc_busy, 2, &v);
    printf("busy %d %d\n", (int)v, kept);
    kept = gc_keeps_xmm(zc_leaf, 2, &v);
    printf("leaf %d %d\n", (int)v, kept);
    return 0;
}
