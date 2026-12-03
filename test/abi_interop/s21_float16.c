/* ABI interop: s21 _Float16 args & returns (SysV xmm ABI), incl. variadic.
 * flags: -mavx512f -mavx512fp16
 * expect: 4780
 * expect: 51a0
 * expect: 7.25
 * expect: 55.00
 * expect: 40.00
 * expect: 3.50
 */
#include <stdio.h>
#include <string.h>
_Float16 zc_addh(_Float16, _Float16);
_Float16 gc_addh(_Float16, _Float16);
_Float16 zc_add9(_Float16,_Float16,_Float16,_Float16,_Float16,_Float16,_Float16,_Float16,_Float16);
_Float16 gc_add9(_Float16,_Float16,_Float16,_Float16,_Float16,_Float16,_Float16,_Float16,_Float16);
double zc_vsumh(int, ...);
double gc_vsumh(int, ...);
double zc_vmix(int, ...);
double gc_vmix(int, ...);
double zc_vnamed(_Float16, ...);
double gc_vnamed(_Float16, ...);
static unsigned short bits(_Float16 h) { unsigned short u; memcpy(&u, &h, 2); return u; }
int main(void) {
    printf("%04x\n", bits(zc_addh(1.5f16, 2.25f16) + gc_addh(1.5f16, 2.25f16)));
    printf("%04x\n", bits(zc_add9(1.0f16, 2.0f16, 3.0f16, 4.0f16, 5.0f16,
                                  6.0f16, 7.0f16, 8.0f16, 9.0f16)));
    printf("%.2f\n", gc_vsumh(3, 1.5f16, 2.5f16, 3.25f16));
    printf("%.2f\n", zc_vsumh(10, 1.0f16, 2.0f16, 3.0f16, 4.0f16, 5.0f16,
                               6.0f16, 7.0f16, 8.0f16, 9.0f16, 10.0f16));
    printf("%.2f\n", zc_vmix(6, 1.0, 2.0f16, 10, 3.0, 4.0f16, 20));
    printf("%.2f\n", gc_vnamed(1.0f16, 2.0f16, 0.5));
    return 0;
}
