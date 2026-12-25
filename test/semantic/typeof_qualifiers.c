/* typeof keeps the qualifiers of an lvalue; values are unqualified. */
#define K(x) _Generic(&(x), const int *: 1, int *: 2, volatile int *: 3, \
                      const volatile int *: 4, default: 9)

typedef const int CI;
typedef volatile int VI;

static const int gc = 1;
static __typeof__(gc) g1, g2;
static volatile int gv;

struct S {
    __typeof__(gc) m;
    CI n;
    __typeof__(gv) w;
};
static struct S st;

static CI fc(void) { return 1; }

static int params(__typeof__(gc) a, CI b) {
    return K(a) == 1 && K(b) == 1;
}

int main(void) {
    const int c = 1;
    volatile int v = 0;
    CI t = 0;
    VI tv = 0;
    const int *pc = &c;

    __typeof__(c) a = 0, a2 = 0;
    __typeof__(v) b;
    __typeof__(*pc) d = 0;
    __typeof__(c) r[2] = {1, 2};
    static __typeof__(c) sl = 3;
    if (K(a) != 1 || K(a2) != 1 || K(b) != 3 || K(d) != 1) return 1;
    if (K(r[0]) != 1 || K(sl) != 1) return 2;
    if (K(g1) != 1 || K(g2) != 1) return 3;
    if (K(t) != 1 || K(tv) != 3) return 4;
    if (K(st.m) != 1 || K(st.n) != 1 || K(st.w) != 3) return 5;
    if (!params(1, 2)) return 6;

    /* Values drop qualifiers. */
    __typeof__((const int)c) x1 = 0;
    __typeof__((CI)c) x2 = 0;
    __typeof__(fc()) x3 = 0;
    __typeof__(c ? c : t) x4 = 0;
    __typeof__(+t) x5 = 0;
    __typeof__(-c) x6 = 0;
    __typeof__((0, v)) x7 = 0;
    __typeof__(~tv) x8 = 0;
    __typeof__(!c) x9 = 0;
    __typeof__(c << 1) x10 = 0;
    __typeof__(c + 0) x11 = 0;
    x1 = x2 = x3 = x4 = x5 = x6 = x7 = x8 = x9 = x10 = x11 = 1;
    if (K(x1) != 2 || K(x2) != 2 || K(x3) != 2 || K(x4) != 2) return 7;
    if (K(x5) != 2 || K(x6) != 2 || K(x7) != 2 || K(x8) != 2) return 8;
    if (K(x9) != 2 || K(x10) != 2 || K(x11) != 2) return 9;
    return 0;
}
