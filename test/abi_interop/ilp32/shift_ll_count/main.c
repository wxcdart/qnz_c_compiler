int shift_ll_count_bits(void);

/* No libc calls: RV32 musl crt link stays integer-only. Exit 0 iff
 * all four checks pass; otherwise exit code is the failing bitmask. */
int main(void) {
    int bits = shift_ll_count_bits();
    return bits == 15 ? 0 : bits;
}
