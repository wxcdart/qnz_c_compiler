/* AArch32 hard-float: double-to-float rounding must not consume GPR save slots. */
float cast_float(double value);

#ifdef PROVIDER
float cast_float(double value) { return (float)(value * 2.0); }
#else
int main(void) {
    register unsigned a __asm__("r4") = 0x2350abcdU;
    register unsigned b __asm__("r5") = 0x5698cdefU;
    register unsigned c __asm__("r6") = 0x86f01234U;
    __asm__ volatile ("" : "+r"(a), "+r"(b), "+r"(c));
    volatile float out = cast_float(2.5);
    __asm__ volatile ("" : "+r"(a), "+r"(b), "+r"(c));
    return (out != 5.0f) | ((a != 0x2350abcdU) << 1) |
           ((b != 0x5698cdefU) << 2) | ((c != 0x86f01234U) << 3);
}
#endif
