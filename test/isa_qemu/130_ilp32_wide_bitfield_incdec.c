/* Sprint 856: ILP32 wide-bitfield ++/-- must use a pair (or a packed
 * byte window). The old unary path dropped carries or used unsupported
 * GPR128 ops. Keep the lvalue evaluation and post-expression result.
 * isa-skip: x86_64 aarch64 riscv64 */
struct Aligned { unsigned long long lo:3, value:40, hi:8; };
struct Packed {
    unsigned lo:30;
    unsigned long long value:40;
    unsigned hi:2;
} __attribute__((packed));
struct Signed { signed long long value:40; };

__attribute__((noinline)) static struct Aligned *once(struct Aligned *p, int *calls) {
    ++*calls;
    return p;
}

int main(void) {
    int calls = 0;
    struct Aligned a;
    a.lo = 5; a.value = 0xffffffffULL; a.hi = 165;
    if (once(&a, &calls)->value++ != 0xffffffffULL || calls != 1) return 1;
    if (a.value != 0x100000000ULL || a.lo != 5 || a.hi != 165) return 2;
    if (--a.value != 0xffffffffULL || a.value != 0xffffffffULL) return 3;

    struct Packed p;
    p.lo = 19; p.value = 0xffffffffULL; p.hi = 2;
    if (++p.value != 0x100000000ULL || p.value != 0x100000000ULL) return 4;
    if (p.value-- != 0x100000000ULL || p.value != 0xffffffffULL) return 5;
    if (p.lo != 19 || p.hi != 2) return 6;

    struct Signed s;
    s.value = -0x100000000LL;
    if (s.value-- != -0x100000000LL || s.value != -0x100000001LL) return 7;
    if (++s.value != -0x100000000LL || s.value != -0x100000000LL) return 8;
    return 0;
}
