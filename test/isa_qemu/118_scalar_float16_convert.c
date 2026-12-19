/* Sprint 760: scalar _Float16 <-> double conversion through the
 * __extendhfdf2/__truncdfhf2 helpers. The RISC-V text emitter moved
 * the helper argument from the arg temp's register/spill instead of
 * the fpslot lowering recorded (the extend arg temp is an integer
 * temp holding the half bits), so both directions returned 0 in
 * text-asm mode while the raw emitter was correct. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

__attribute__((noinline)) static double widen(_Float16 h) { return (double)h; }
__attribute__((noinline)) static _Float16 narrow(double d) { return (_Float16)d; }

static uint16_t bits16(_Float16 h) { uint16_t b; memcpy(&b, &h, 2); return b; }

int main(void) {
    int fails = 0;
    _Float16 h = narrow(2.5);
    if (bits16(h) != 0x4100) { printf("FAIL narrow bits %04x\n", bits16(h)); fails++; }
    if (widen(h) != 2.5) { printf("FAIL widen %g\n", widen(h)); fails++; }
    _Float16 h2 = narrow(-3.25);
    if (bits16(h2) != 0xC280) { printf("FAIL narrow2 bits %04x\n", bits16(h2)); fails++; }
    if (widen(h2) != -3.25) { printf("FAIL widen2 %g\n", widen(h2)); fails++; }
    double sum = (double)narrow(1.5) + (double)narrow(0.25);
    if (sum != 1.75) { printf("FAIL sum %g\n", sum); fails++; }
    printf(fails ? "FAIL %d\n" : "OK\n", fails);
    return fails != 0;
}
