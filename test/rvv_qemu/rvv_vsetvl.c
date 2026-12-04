#include <riscv_vector.h>
#include <stdio.h>
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main(void) {
    int fails = 0;
    CHECK(__riscv_vsetvl_e32m1(0) == 0);
    CHECK(__riscv_vsetvl_e32m1(3) == 3);
    CHECK(__riscv_vsetvl_e32m1(4) == 4);
    CHECK(__riscv_vsetvl_e32m1(5) == 4);
    CHECK(__riscv_vsetvl_e32m1(1000) == 4);
    CHECK(__riscv_vsetvlmax_e32m1() == 4);
    CHECK(__riscv_vsetvlmax_e8m1() == 16);
    CHECK(__riscv_vsetvl_e64m1(3) == 2);
    CHECK(__riscv_vsetvl_e16m1(7) == 7);
    return fails ? 1 : 0;
}
