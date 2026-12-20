/* Named operands count the eight written outputs, then the written inputs.
 * Numeric matching constraints keep this at nine live operand registers. */
#if defined(__riscv)
typedef unsigned int asm_input_t;
#else
typedef unsigned long long asm_input_t;
#endif

static __attribute__((noinline)) int named_wide(int start, asm_input_t last) {
    int d1, d2, d3, d4, d5, d6, d7;
#if defined(__x86_64__)
    __asm__("addl %k[a], %k[r]\n\taddl %k[b], %k[r]\n\taddl %k[c], %k[r]"
            : [r] "+r"(start), "=r"(d1), "=r"(d2), "=r"(d3),
              "=r"(d4), "=r"(d5), "=r"(d6), "=r"(d7)
            : "1"(3), [a] "2"(5), [b] "3"(7), "4"(13),
              "5"(17), "6"(19), "7"(23), [c] "r"(last));
#elif defined(__aarch64__)
    __asm__("add %w[r], %w[r], %w[a]\n\tadd %w[r], %w[r], %w[b]\n\tadd %w[r], %w[r], %w[c]"
            : [r] "+r"(start), "=r"(d1), "=r"(d2), "=r"(d3),
              "=r"(d4), "=r"(d5), "=r"(d6), "=r"(d7)
            : "1"(3), [a] "2"(5), [b] "3"(7), "4"(13),
              "5"(17), "6"(19), "7"(23), [c] "r"(last));
#elif defined(__riscv)
    __asm__("add %[r], %[r], %[a]\n\tadd %[r], %[r], %[b]\n\tadd %[r], %[r], %[c]"
            : [r] "+r"(start), "=r"(d1), "=r"(d2), "=r"(d3),
              "=r"(d4), "=r"(d5), "=r"(d6), "=r"(d7)
            : "1"(3), [a] "2"(5), [b] "3"(7), "4"(13),
              "5"(17), "6"(19), "7"(23), [c] "r"(last));
#else
    start += 12 + last;
#endif
    return start;
}

int main(void) {
#if defined(__x86_64__) || defined(__aarch64__)
    return named_wide(1, 0x10000000bULL) != 24;
#else
    return named_wide(1, 11) != 24;
#endif
}
