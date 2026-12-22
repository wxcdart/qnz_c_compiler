/* Sprint 993: ll-count shift result (971) crossing a TU boundary.
 * Caller computes x << n with a long long count; the 32-bit result
 * must occupy exactly one argument slot fixed, variadic, and on the
 * stack, and widen correctly in the callee. */
int fixed_check(int shifted, int sentinel);
int tail_check(int marker, ...);
int pad_check(int a, int b, int c, int d, int e, int f, int g, int h,
              int shifted, int sentinel);
unsigned long long widen_check(unsigned x, long long n);

int shift_ll_count_bits(void) {
    volatile int x = 3;
    volatile long long n = 2;
    volatile unsigned hi = 0x20000000u;
    int r = 0;
    if (fixed_check(x << n, 17)) r |= 1;
    if (tail_check(9, x << n, 17)) r |= 2;
    if (pad_check(1, 2, 3, 4, 5, 6, 7, 8, x << n, 17)) r |= 4;
    if (widen_check(hi, n) == 0x80000000ULL) r |= 8;
    return r;
}
