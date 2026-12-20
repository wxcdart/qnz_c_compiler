/* Use distinct caller-supplied result codes and check the operand is read once. */
#define CLASS(x) __builtin_fpclassify((signed char)255, 23, sizeof(int) + 91, 42, 9, (x))

static const unsigned long long dbits[] = {
    0, 0x8000000000000000ULL, 1, 0x800fffffffffffffULL,
    0x8010000000000000ULL, 0x7fefffffffffffffULL,
    0x7ff0000000000000ULL, 0xfff0000000000000ULL, 0xfff8000000000001ULL,
};
static const unsigned fbits[] = {
    0, 0x80000000U, 1, 0x807fffffU, 0x80800000U,
    0x7f7fffffU, 0x7f800000U, 0xff800000U, 0xffc00001U,
};
static const int expected[] = {9, 9, 42, 42, 95, 95, 23, 23, -1};
static volatile unsigned reads;

__attribute__((noinline)) static float once(float f) {
    reads++;
    return f;
}

int main(void) {
    for (unsigned i = 0; i < sizeof expected / sizeof expected[0]; i++) {
        volatile union { unsigned long long bits; double value; } d = {.bits = dbits[i]};
        volatile union { unsigned bits; float value; } f = {.bits = fbits[i]};
        if (CLASS(d.value) != expected[i]) return (int)i + 1;
        if (CLASS(once(f.value)) != expected[i]) return (int)i + 20;
    }
    volatile double one = 1.0;
    enum { A = 6, B = 8 };
    if (__builtin_fpclassify(A, B, __builtin_constant_p(5), 0, -1, one) != 1) return 31;
    return reads != sizeof expected / sizeof expected[0];
}
