#if defined(__x86_64__) || defined(__aarch64__)
#if defined(__aarch64__)
typedef long double quad;
#else
typedef __float128 quad;
#endif
union bits128 {
    quad value;
    struct { unsigned long long lo, hi; } words;
};
#define CLASS(q) __builtin_fpclassify(-1, 2, 3, 4, 5, (q))
int main(void) {
    volatile union bits128 zero, sub, normal, inf, nan;
    zero.words.lo = 0; zero.words.hi = 0x8000000000000000ULL;
    sub.words.lo = 1; sub.words.hi = 0;
    normal.words.lo = 0; normal.words.hi = 0x0001000000000000ULL;
    inf.words.lo = 0; inf.words.hi = 0xffff000000000000ULL;
    nan.words.lo = 1; nan.words.hi = 0x7fff800000000000ULL;
    if (CLASS(zero.value) != 5) return 1;
    if (CLASS(sub.value) != 4) return 2;
    if (CLASS(normal.value) != 3) return 3;
    if (CLASS(inf.value) != 2) return 4;
    if (CLASS(nan.value) != -1) return 5;
    return 0;
}
#else
int main(void) { return 0; }
#endif
