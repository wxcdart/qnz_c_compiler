/* Sprint 861: integer compound division/remainder use the common
 * precision and signedness before storing back into the bit-field. */
struct S40 { signed long long n:40; };
struct U40 { unsigned long long n:40; };
struct S36 { signed long long n:36; };
struct U36 { unsigned long long n:36; };
struct Packed {
    unsigned lo:30;
    signed long long n:40;
    unsigned hi:2;
} __attribute__((packed));

__attribute__((noinline)) static int check(unsigned long long divisor,
                                           unsigned short_divisor,
                                           long long signed_divisor) {
    struct S40 s;
    s.n = -9;
    if ((s.n /= divisor) != 499778012624LL || s.n != 499778012624LL) return 1;
    s.n = -9;
    if ((s.n %= divisor) != 7 || s.n != 7) return 2;
    s.n = -9;
    if ((s.n /= short_divisor) != 0 || s.n != 0) return 3;
    s.n = -9;
    if ((s.n %= short_divisor) != -9 || s.n != -9) return 4;

    struct U40 u;
    u.n = divisor;
    s.n = -9;
    if ((s.n /= u.n) != 99955602524LL || s.n != 99955602524LL) return 5;
    s.n = -9;
    if ((s.n %= u.n) != 3 || s.n != 3) return 6;
    struct U36 un;
    un.n = divisor;
    s.n = -9;
    if ((s.n %= un.n) != -9 || s.n != -9) return 7;

    u.n = 9;
    if ((u.n /= signed_divisor) != 1099511627773ULL || u.n != 1099511627773ULL) return 8;
    u.n = 1099511627773ULL;
    struct S36 sn;
    sn.n = signed_divisor;
    if ((u.n /= sn.n) != 1 || u.n != 1) return 9;

    struct Packed p;
    p.lo = 17; p.n = -9; p.hi = 2;
    if ((p.n /= divisor) != 499778012624LL || p.n != 499778012624LL) return 10;
    if (p.lo != 17 || p.hi != 2) return 11;
    p.n = -9;
    if ((p.n %= divisor) != 7 || p.n != 7 || p.lo != 17 || p.hi != 2) return 12;
    return 0;
}

int main(void) { return check(11ULL, 11U, -3LL); }
