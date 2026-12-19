#if defined(__x86_64__)
static int first, second;

__attribute__((noinline)) static int *select_pointer(unsigned index, unsigned low,
                                                      int *candidate, int *backup) {
    __asm__("cmp %1, %2\ncmova %3, %0" : "+r"(candidate)
            : "r"(index), "r"(low), "r"(backup) : "cc");
    return candidate;
}

__attribute__((noinline)) static unsigned select32(unsigned a, unsigned b,
                                                  unsigned x, unsigned y) {
    __asm__("cmpl %1, %2\ncmoval %3, %0" : "+r"(x)
            : "r"(a), "r"(b), "r"(y) : "cc");
    return x;
}

__attribute__((noinline)) static unsigned short select16(unsigned short a, unsigned short b,
                                                        unsigned short x, unsigned short y) {
    __asm__("cmpw %1, %2\ncmovaw %3, %0" : "+r"(x)
            : "r"(a), "r"(b), "r"(y) : "cc");
    return x;
}
#endif

int main(void) {
#if defined(__x86_64__)
    if (select_pointer(0, 1, &first, &second) != &second) return 1;
    if (select_pointer(1, 1, &first, &second) != &first) return 2;
    if (select_pointer(~0u, 1, &first, &second) != &first) return 3;
    if (select32(0, ~0u, 0x12345678u, 0xfedcba98u) != 0xfedcba98u) return 4;
    if (select32(2, 0, 0x12345678u, 0xfedcba98u) != 0x12345678u) return 5;
    if (select16(0, 65535, 0x1234, 0xedcb) != 0xedcb) return 6;
    if (select16(7, 7, 0x1234, 0xedcb) != 0x1234) return 7;
#endif
    return 0;
}
