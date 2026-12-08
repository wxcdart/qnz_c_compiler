#include <stdio.h>
/* Sprint 427: an integer _Complex parameter lost its imaginary half on
 * riscv32/aarch32 (the 8-byte value travelled as one register word). */
__attribute__((noinline)) long sum(_Complex long z) {
    return __real__ z * 10 + __imag__ z;
}
__attribute__((noinline)) long sum2(int a, _Complex long z, int b) {
    return a + __real__ z * 10 + __imag__ z * 100 + b * 1000;
}
__attribute__((noinline)) long sum3(int a, int b, int c, int d, int e, _Complex long z, int f) {
    return a + b + c + d + e + __real__ z * 10 + __imag__ z * 100 + f * 1000;
}
int main(void) {
    _Complex long z;
    __real__ z = 7;
    __imag__ z = 8;
    printf("sum %ld\n", sum(z));
    printf("sum2 %ld\n", sum2(1, z, 2));
    printf("sum3 %ld\n", sum3(1, 1, 1, 1, 1, z, 2));
    return 0;
}
