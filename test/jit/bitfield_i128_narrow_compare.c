#if defined(__LP64__)
typedef struct {
    signed int padding : 3;
    unsigned int flag : 4;
    signed __int128 field : 33;
} SignedField;

typedef struct {
    unsigned int flag : 4;
    unsigned __int128 field : 33;
} UnsignedField;

static __attribute__((noinline)) int view(const SignedField *p, long long want) {
    return p->field == want && p->field < 0;
}

int main(void) {
    volatile long long want = -123456789LL;
    volatile long long minimum = -4294967296LL;
    volatile unsigned long long upper = 8589934591ULL;
    SignedField x = { -3, 12, -123456789LL };
    SignedField y = { -2, 1, -4294967296LL };
    UnsignedField z = { 9, 8589934591ULL };

    if ((long long)x.field != want || x.field != want) return 1;
    if (!view(&x, want) || x.field >= 0 || want != x.field) return 2;
    if (y.field != minimum || y.field >= x.field) return 3;
    if (z.field != upper || z.field < 4294967296ULL) return 4;
    if (z.flag != 9 || x.padding != -3 || x.flag != 12) return 5;
    return 0;
}
#else
int main(void) { return 0; }
#endif
