#include "cases.h"

long long signed_words(int which) {
    return which ? -0x1234567889abcdeLL : 0x23456789abcdef01LL;
}

unsigned long long unsigned_words(int which) {
    return which ? 0xfedcba9876543210ULL : 0xa1b2c3d4f0e1d2c3ULL;
}

long long widen_signed(int x) {
    return x;
}

unsigned long long widen_unsigned(unsigned x) {
    return x;
}
