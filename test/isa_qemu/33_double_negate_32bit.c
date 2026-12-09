/* Sprint 455: unary minus on double/float was a no-op on riscv32 and
 * aarch32. The sign flip loaded one 4-byte word at the low address and
 * xored a 64-bit mask (truncated to 0), so -x == x. The sign bit lives
 * in the high word on a little-endian 32-bit target. */
#include <stdio.h>
int main(void) {
    volatile double n = -2.5, z = 0.0, p = 2.5;
    volatile float f = -1.5f;
    double a = -n, b = -p, c = -(n * 2.0);
    float g = -f;
    printf("%.2f %.2f %.2f %.2f\n", a, b, c, (double)g);
    printf("%d %d %d %d | %d %d %d %d | %d %d\n", n < z, n <= z, n > z, n >= z,
           p < z, p <= z, p > z, p >= z, f < 0, n < 0);
    return 0;
}
