/* Each source value is loaded from volatile storage so the word-pair
 * runtime lowering is tested independently of constant folding. */
static const struct {
    unsigned long long value, swapped;
    int clz, ctz, clrsb, pop, ffs;
} cases[] = {
    {0x0000000000000000ULL, 0x0000000000000000ULL, 0, 0, 63, 0, 0},
    {0x0000000000000001ULL, 0x0100000000000000ULL, 63, 0, 62, 1, 1},
    {0x0000000000000002ULL, 0x0200000000000000ULL, 62, 1, 61, 1, 2},
    {0x0000000080000000ULL, 0x0000008000000000ULL, 32, 31, 31, 1, 32},
    {0x00000000ffffffffULL, 0xffffffff00000000ULL, 32, 0, 31, 32, 1},
    {0x0000000100000000ULL, 0x0000000001000000ULL, 31, 32, 30, 1, 33},
    {0x8000000000000000ULL, 0x0000000000000080ULL, 0, 63, 0, 1, 64},
    {0x8000000000000001ULL, 0x0100000000000080ULL, 0, 0, 0, 2, 1},
    {0x4000000000000000ULL, 0x0000000000000040ULL, 1, 62, 0, 1, 63},
    {0xc000000000000000ULL, 0x00000000000000c0ULL, 0, 62, 1, 2, 63},
    {0xff00cc8844221101ULL, 0x0111224488cc00ffULL, 0, 0, 7, 21, 1},
    {0xffffffff00000000ULL, 0x00000000ffffffffULL, 0, 32, 31, 32, 33},
    {0xfffffffffffffffeULL, 0xfeffffffffffffffULL, 0, 1, 62, 63, 2},
    {0xffffffffffffffffULL, 0xffffffffffffffffULL, 0, 0, 63, 64, 1},
};

static volatile unsigned reads;
__attribute__((noinline)) static unsigned long long once(unsigned long long x) {
    reads++;
    return x;
}

int main(void) {
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        volatile union { unsigned long long u; long long s; } bits = {.u = cases[i].value};
        if (bits.u && (__builtin_clzll(bits.u) != cases[i].clz ||
                       __builtin_ctzll(bits.u) != cases[i].ctz)) return 1;
        if (__builtin_clrsbll(bits.s) != cases[i].clrsb) return 2;
        if (__builtin_popcountll(bits.u) != cases[i].pop ||
            __builtin_parityll(bits.u) != (cases[i].pop & 1)) return 3;
        if (__builtin_ffsll(bits.s) != cases[i].ffs) return 4;
        if (__builtin_bswap64(once(bits.u)) != cases[i].swapped) return 5;
    }
    volatile int neg_one = -1;
    volatile unsigned high_word = 0x80000000U;
    if (__builtin_popcountll(neg_one) != 64 || __builtin_clzll(high_word) != 32) return 6;
    return reads != sizeof cases / sizeof cases[0];
}
