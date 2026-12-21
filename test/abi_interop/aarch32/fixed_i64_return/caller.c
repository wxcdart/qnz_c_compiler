#include "cases.h"

int exercise(void) {
    long long (*volatile si)(int) = signed_words;
    unsigned long long (*volatile ui)(int) = unsigned_words;
    long long s = signed_words(0);
    unsigned long long u = unsigned_words(0);
    long long si_value = si(1);
    unsigned long long ui_value = ui(1);
    return (s + 2 != 0x23456789abcdef03LL ? 1 : 0) |
           ((u ^ 3ULL) != 0xa1b2c3d4f0e1d2c0ULL ? 2 : 0) |
           (si_value != -0x1234567889abcdeLL ? 4 : 0) |
           (ui_value != 0xfedcba9876543210ULL ? 8 : 0) |
           (widen_signed(-2147483647) != -2147483647LL ? 16 : 0) |
           (widen_unsigned(0x87654321U) != 0x87654321ULL ? 32 : 0);
}
