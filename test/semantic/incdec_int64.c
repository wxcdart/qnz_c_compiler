/* 64-bit ++ and -- must carry and borrow across the word boundary. */
static long long g;
struct S {
    long long m;
    long long n[2];
    long long b : 40;
};
static struct S st;

static long long bump(long long v) {
    v++;
    return v;
}

int main(void) {
    volatile long long seed = 0xffffffffLL;
    long long a = seed;
    if (a++ != 0xffffffffLL || a != 0x100000000LL) return 1;
    if (a-- != 0x100000000LL || a != 0xffffffffLL) return 2;
    if (++a != 0x100000000LL || --a != 0xffffffffLL) return 3;
    a = 0;
    a--;
    if (a != -1LL) return 4;
    if (bump(seed) != 0x100000000LL) return 5;

    g = seed;
    g++;
    if (g != 0x100000000LL) return 6;

    st.m = seed;
    st.m++;
    st.n[1] = seed;
    st.n[1]++;
    st.b = seed;
    st.b++;
    if (st.m != 0x100000000LL || st.n[1] != 0x100000000LL) return 7;
    if (st.b != 0x100000000LL) return 8;

    struct S *p = &st;
    long long *q = &st.n[1];
    (*q)--;
    p->m--;
    if (*q != 0xffffffffLL || p->m != 0xffffffffLL) return 9;

    static unsigned long long u;
    u = (unsigned long long)seed;
    u++;
    if (u != 0x100000000ULL) return 10;

    _Atomic long long at = seed;
    at++;
    if (at != 0x100000000LL) return 11;
    at--;
    if (at != 0xffffffffLL) return 12;
    return 0;
}
