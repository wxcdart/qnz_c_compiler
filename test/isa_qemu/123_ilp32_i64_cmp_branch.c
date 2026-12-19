/* Sprint 775: compare+branch on 64-bit word pairs, and value-use controls. */
static volatile unsigned events;

#define CHECK_BRANCH(name, type, relation) \
    __attribute__((noinline)) static int name(type a, type b) { \
        if (a relation b) { events += 1; return 1; } \
        events += 3; return 0; \
    }

CHECK_BRANCH(slt, long long, <)
CHECK_BRANCH(sle, long long, <=)
CHECK_BRANCH(sgt, long long, >)
CHECK_BRANCH(sge, long long, >=)
CHECK_BRANCH(eq, long long, ==)
CHECK_BRANCH(ne, long long, !=)
CHECK_BRANCH(ult, unsigned long long, <)
CHECK_BRANCH(ule, unsigned long long, <=)
CHECK_BRANCH(ugt, unsigned long long, >)
CHECK_BRANCH(uge, unsigned long long, >=)

__attribute__((noinline)) static int signed_bits(long long a, long long b) {
    return slt(a, b) + 2 * sle(a, b) + 4 * sgt(a, b) + 8 * sge(a, b) +
           16 * eq(a, b) + 32 * ne(a, b);
}

__attribute__((noinline)) static int unsigned_bits(unsigned long long a, unsigned long long b) {
    return ult(a, b) + 2 * ule(a, b) + 4 * ugt(a, b) + 8 * uge(a, b);
}

__attribute__((noinline)) static int kept_value(long long a, long long b) {
    int keep = a < b;
    if (keep) events += 1;
    return keep + 5;
}

static volatile long long left = -9223372036854775807LL - 1;
static volatile long long right = 9223372036854775807LL;

int main(void) {
    /* Differing signed high words, low-word ties and unsigned top bit. */
    if (signed_bits(left, right) != 35) return 1;
    if (signed_bits(right, left) != 44) return 2;
    if (signed_bits(left, left) != 26) return 3;
    if (signed_bits(4294967295LL, 2147483647LL) != 44) return 4;
    if (unsigned_bits(4294967295ULL, 4294967296ULL) != 3) return 5;
    if (unsigned_bits((unsigned long long)left, (unsigned long long)right) != 12) return 6;
    if (unsigned_bits(4294967295ULL, 4294967295ULL) != 10) return 7;
    if (events != 72) return 8; /* All calls took their expected branch. */
    if (kept_value(left, right) != 6 || kept_value(right, left) != 5) return 9;
    return 0;
}
