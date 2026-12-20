/* Exercise runtime classification, including the original width of float. */
static const unsigned long long doubles[] = {
    0, 0x8000000000000000ULL, 1, 0x000fffffffffffffULL, 0x0010000000000000ULL,
    0x7fefffffffffffffULL, 0xffefffffffffffffULL, 0x800fffffffffffffULL,
    0x8010000000000000ULL, 0x7ff0000000000000ULL, 0xfff0000000000000ULL,
    0x7ff8000000000001ULL, 0x7ff0000000000001ULL,
};
static const unsigned floats[] = {
    0, 0x80000000U, 1, 0x007fffffU, 0x00800000U, 0x7f7fffffU,
    0xff7fffffU, 0x807fffffU, 0x80800000U, 0x7f800000U, 0xff800000U,
    0x7fc00001U, 0x7f800001U,
};
static const unsigned char normal[] = {0, 0, 0, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0};
static volatile unsigned evaluations;

__attribute__((noinline)) static float once(float x) {
    evaluations++;
    return x;
}

int main(void) {
    for (unsigned i = 0; i < sizeof normal; i++) {
        volatile union { unsigned long long bits; double value; } d = {.bits = doubles[i]};
        volatile union { unsigned bits; float value; } f = {.bits = floats[i]};
        if (!!__builtin_isnormal(d.value) != normal[i]) return (int)i + 1;
        if (!!__builtin_isnormal(once(f.value)) != normal[i]) return (int)i + 20;
    }
    return evaluations != sizeof normal;
}
