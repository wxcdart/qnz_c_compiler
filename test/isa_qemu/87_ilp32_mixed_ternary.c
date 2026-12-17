/* Sprint 656: each mixed integer ternary arm defines the whole 64-bit
 * result. The signedness of the narrow operand controls its extension. */
#include <limits.h>
#include <stdio.h>

__attribute__((noinline)) static long long signed_first(int c, int n, long long w) {
    return c ? n : w;
}

__attribute__((noinline)) static long long signed_second(int c, int n, long long w) {
    return c ? w : n;
}

__attribute__((noinline)) static long long unsigned_first(int c, unsigned n, long long w) {
    return c ? n : w;
}

__attribute__((noinline)) static long long unsigned_second(int c, unsigned n, long long w) {
    return c ? w : n;
}

__attribute__((noinline)) static unsigned long long to_unsigned(int c, int n, unsigned long long w) {
    return c ? n : w;
}

__attribute__((noinline)) static long long both_wide(int c, long long a, long long b) {
    return c ? a : b;
}

__attribute__((noinline)) static long long folded_unsigned(unsigned n, long long w) {
    return 1 ? n : w;
}

__attribute__((noinline)) static unsigned long long folded_signed(int n, unsigned long long w) {
    return 0 ? w : n;
}

int main(void) {
    volatile int yes = 1, no = 0, neg = INT_MIN, pos = 21;
    volatile unsigned top = 0x80000000U;
    volatile long long wide = 0x1234567811223344LL, other = -0x100000001LL;
    int ok = signed_first(yes, neg, wide) == INT_MIN &&
             signed_first(yes, pos, wide) == 21 && signed_first(no, neg, wide) == wide &&
             signed_second(no, neg, wide) == INT_MIN && signed_second(yes, neg, wide) == wide &&
             unsigned_first(yes, top, wide) == 0x80000000LL && unsigned_first(no, top, wide) == wide &&
             unsigned_second(no, top, wide) == 0x80000000LL && unsigned_second(yes, top, wide) == wide &&
             to_unsigned(yes, neg, wide) == 0xffffffff80000000ULL &&
             both_wide(yes, wide, other) == wide && both_wide(no, wide, other) == other &&
             folded_unsigned(top, wide) == 0x80000000LL && folded_signed(neg, wide) == 0xffffffff80000000ULL;
    printf("mixed ternary ok=%d\n", ok);
    return !ok;
}
