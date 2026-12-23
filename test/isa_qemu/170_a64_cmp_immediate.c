/* Sprint 1053: preserve full-width constants when CMP cannot encode them.
 * isa-skip: x86_64 aarch32 riscv64 riscv32
 */
#define HIGH 0x8000000000000000ULL
#define MAX_SHIFTED 0xfff000ULL
#define NEG_SHIFTED 0xffffffffff001000ULL

static __attribute__((noinline)) int high_equal(unsigned long long v) { return v == HIGH; }
static __attribute__((noinline)) int high_branch(unsigned long long v) {
    if (v < HIGH) return 23;
    return 41;
}
static __attribute__((noinline)) int zero_equal(unsigned long long v) { return v == 0; }
static __attribute__((noinline)) int small_equal(unsigned long long v) { return v == 4095; }
static __attribute__((noinline)) int shifted_equal(unsigned long long v) { return v == MAX_SHIFTED; }
static __attribute__((noinline)) int shifted_negative(unsigned long long v) {
    return v == NEG_SHIFTED;
}
static __attribute__((noinline)) int out_of_range(unsigned long long v) { return v == 0xfff001ULL; }

int main(void) {
    volatile unsigned long long high = HIGH, zero = 0, below = HIGH - 1;
    volatile unsigned long long small = 4095, shifted = MAX_SHIFTED, outside = MAX_SHIFTED + 1;
    volatile unsigned long long neg = NEG_SHIFTED, other = NEG_SHIFTED - 1;
    if (!high_equal(high) || high_equal(zero) || high_equal(below)) return 1;
    if (high_branch(high) != 41 || high_branch(zero) != 23 || high_branch(below) != 23) return 2;
    if (!zero_equal(zero) || zero_equal(high)) return 3;
    if (!small_equal(small) || small_equal(zero)) return 4;
    if (!shifted_equal(shifted) || shifted_equal(outside)) return 5;
    if (!shifted_negative(neg) || shifted_negative(other)) return 6;
    if (!out_of_range(outside) || out_of_range(shifted)) return 7;
    return 0;
}
