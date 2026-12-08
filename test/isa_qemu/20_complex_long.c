#include <stdio.h>
/* Sprint 425: an integer _Complex return lost data. (1) On riscv32/aarch32 an
 * 8-byte _Complex long returned only the real word, so the imaginary half was 0.
 * (2) The return path loaded the first half into the return register and then
 * computed the second address, which the allocator could place in that same
 * register: riscv64 returned a stack address as the real part. */
__attribute__((noinline)) _Complex long mk(long a, long b) {
    _Complex long z;
    __real__ z = a;
    __imag__ z = b;
    return z;
}
__attribute__((noinline)) _Complex long k(void) {
    _Complex long z;
    __real__ z = 3;
    __imag__ z = 4;
    return z;
}
int main(void) {
    _Complex long z = mk(5, 6);
    long r = __real__ z, i = __imag__ z;
    printf("mk %ld %ld\n", r, i);
    z = k();
    r = __real__ z; i = __imag__ z;
    printf("k %ld %ld\n", r, i);
    return 0;
}
