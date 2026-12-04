/* ABI interop: s26 __bf16 args & returns (SysV xmm ABI).
 * __bf16 travels as bfloat16 patterns in the low 16 bits of xmm
 * registers (then 8-byte stack slots), unnamed ... args stay bf16
 * (no promotion to double), and va_arg(ap, __bf16) reads them back.
 * flags: none
 * expect: 4070
 * expect: 4070
 * expect: 40c0
 * expect: 4110
 * expect: 15.00
 * expect: 6.00
 * expect: 10.00
 * expect: 40.00
 */
#include <stdio.h>
#include <string.h>
__bf16 zc_addbf(__bf16, __bf16);
__bf16 gc_addbf(__bf16, __bf16);
__bf16 zc_threebf(__bf16, __bf16, __bf16);
__bf16 gc_add9bf(__bf16, __bf16, __bf16, __bf16, __bf16, __bf16, __bf16, __bf16, __bf16);
double zc_mixbf(float, __bf16, double, __bf16);
double gc_vsum(int, ...);
double zc_vsum(int, ...);
double gc_vmix(int, ...);
static unsigned short bits(__bf16 v) {
    unsigned short u;
    memcpy(&u, &v, 2);
    return u;
}
int main(void) {
    printf("%04x\n", bits(zc_addbf((__bf16)1.5f, (__bf16)2.25f)));
    printf("%04x\n", bits(gc_addbf((__bf16)1.5f, (__bf16)2.25f)));
    printf("%04x\n", bits(zc_threebf((__bf16)1.0f, (__bf16)2.0f, (__bf16)3.0f)));
    printf("%04x\n", bits(gc_add9bf((__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f,
                                    (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f,
                                    (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f)));
    printf("%.2f\n", zc_mixbf(1.0f, (__bf16)2.0f, 4.0, (__bf16)8.0f));
    printf("%.2f\n", gc_vsum(3, (__bf16)1.0f, (__bf16)2.0f, (__bf16)3.0f));
    printf("%.2f\n", zc_vsum(10, (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f,
                              (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f, (__bf16)1.0f,
                              (__bf16)1.0f, (__bf16)1.0f));
    printf("%.2f\n", gc_vmix(6, 1.0, (__bf16)2.0f, 10, 3.0, (__bf16)4.0f, 20));
    return 0;
}
