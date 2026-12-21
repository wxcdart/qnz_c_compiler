#include "cases.h"

union Pair return_pair(int a, int b, int c, int d, int e) {
    long long n = a + 2 * b + 4 * c + 8 * d + 16 * e;
    if (a < 0) return (union Pair){ .wide = 0x13579bdf00000000LL + n };
    union Pair out;
    out.wide = 0x1234567800000000LL + n;
    return out;
}

union Word return_word(unsigned x) {
    union Word out;
    out.u = x ^ 0xfff00000u;
    return out;
}

struct Record return_record(int x) {
    struct Record out;
    out.first = x;
    out.second = x + 7;
    return out;
}
