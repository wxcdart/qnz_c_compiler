/* Runtime bit tests. Using a payload with nonzero bits in both words detects
 * an implementation that copies more than the single sign bit. */
union dbits { double fp; unsigned long long bits; };
union fbits { float fp; unsigned bits; };

static const unsigned long long magnitudes[] = {
    0, 1, 0x000fffffffffffffULL, 0x3ffbcd123456789aULL,
    0x7ff0000000000000ULL, 0x7ff8bc123456789aULL, 0x7ff0bc123456789aULL,
};
static const unsigned float_magnitudes[] = {
    0, 1, 0x007fffffU, 0x3f8abcdeU, 0x7f800000U,
};

int main(void) {
    const unsigned long long hi = 0x8000000000000000ULL;
    for (unsigned i = 0; i < sizeof magnitudes / sizeof magnitudes[0]; i++) {
        volatile union dbits pos = {.bits = magnitudes[i]};
        volatile union dbits neg = {.bits = magnitudes[i] | hi};
        volatile union dbits pos_zero = {.bits = 0};
        volatile union dbits neg_zero = {.bits = hi};
        if (__builtin_signbit(pos.fp) || !__builtin_signbit(neg.fp)) return 1;
        union dbits got_neg = {.fp = __builtin_copysign(pos.fp, neg_zero.fp)};
        union dbits got_pos = {.fp = __builtin_copysign(neg.fp, pos_zero.fp)};
        if (got_neg.bits != neg.bits || got_pos.bits != pos.bits) return 2;
    }
    for (unsigned i = 0; i < sizeof float_magnitudes / sizeof float_magnitudes[0]; i++) {
        volatile union fbits pos = {.bits = float_magnitudes[i]};
        volatile union fbits neg = {.bits = float_magnitudes[i] | 0x80000000U};
        if (__builtin_signbitf(pos.fp) || !__builtin_signbitf(neg.fp)) return 3;
    }
    return 0;
}
