/* ABI interop: s22 __float128 / _Float128 args & returns (SysV xmm ABI).
 * One XMM register per value (SSE+SSEUP class) carries the 16-byte
 * IEEE binary128 value.
 * flags: none
 * expect: 0000000000000000
 * expect: 0000000000000000
 * expect: 4.75
 * expect: 6.00
 * expect: 40.00
 */
#include <stdio.h>
#include <string.h>
__float128 zc_add128(__float128, __float128);
__float128 gc_add128(__float128, __float128);
__float128 zc_three128(__float128, __float128, __float128);
__float128 gc_three128(__float128, __float128, __float128);
double zc_vsum128(int, ...);
double gc_vsum128(int, ...);
double zc_vmix128(int, ...);
double gc_vmix128(int, ...);
static unsigned long long lo128(__float128 h) {
    unsigned long long a, b;
    memcpy(&a, &h, 8);
    memcpy(&b, ((char *)&h) + 8, 8);
    return a;
}
int main(void) {
    __float128 r1 = zc_add128(1.5Q, 2.25Q);
    __float128 r2 = gc_add128(1.5Q, 2.25Q);
    printf("%016llx\n", lo128(r1));
    printf("%016llx\n", lo128(r2));
    printf("%.2f\n", (double)gc_vsum128(2, 1.5Q, 3.25Q));
    printf("%.2f\n", (double)zc_three128(1.0Q, 2.0Q, 3.0Q));
    printf("%.2f\n", (double)gc_vmix128(6, 1.0, 2.0Q, 10, 3.0, 4.0Q, 20));
    return 0;
}
