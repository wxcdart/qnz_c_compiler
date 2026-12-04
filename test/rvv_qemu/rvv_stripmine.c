#include <riscv_vector.h>
#include <stdio.h>
#include <stdint.h>
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static void vadd(int32_t *o, const int32_t *a, const int32_t *b, size_t n) {
    for (size_t vl; n > 0; n -= vl, a += vl, b += vl, o += vl) {
        vl = __riscv_vsetvl_e32m1(n);
        vint32m1_t x = __riscv_vle32_v_i32m1(a, vl);
        vint32m1_t y = __riscv_vle32_v_i32m1(b, vl);
        __riscv_vse32_v_i32m1(o, __riscv_vadd_vv_i32m1(x, y, vl), vl);
    }
}
int main(void) {
    int fails = 0;
    int32_t a[37], b[37], o[40];
    for (int i = 0; i < 37; i++) { a[i] = i; b[i] = 100 * i; }
    for (int i = 0; i < 40; i++) o[i] = -1;
    vadd(o, a, b, 37);
    for (int i = 0; i < 37; i++) CHECK(o[i] == 101 * i);
    for (int i = 37; i < 40; i++) CHECK(o[i] == -1);
    return fails ? 1 : 0;
}
