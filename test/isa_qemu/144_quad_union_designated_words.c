/* Sprint 878: the selected initializer member supplies the destination type.
 * Binary128 lowering is active on x86-64 and AArch64 only.
 * isa-skip: aarch32 riscv32 riscv64
 */
#if defined(__aarch64__)
typedef long double quad;
#else
typedef __float128 quad;
#endif

struct words { unsigned long long lo, hi; };
union quad_first { quad value; struct words words; };
union words_first { struct words words; quad value; };
struct guarded { union quad_first slot; unsigned long long after; };

int main(void) {
    volatile struct guarded a = {
        .after = 0x789abcdef0123456ULL,
        .slot = {.words = {1, 0x0001000000000000ULL}},
    };
    volatile union quad_first b = {.words.hi = 0xfedcba9876543210ULL, .words.lo = 7};
    volatile union words_first c = {.value = 1.5};
    volatile union quad_first d = {.value = 3};
    if (a.slot.words.lo != 1 || a.slot.words.hi != 0x0001000000000000ULL) return 1;
    if (a.after != 0x789abcdef0123456ULL) return 2;
    if (b.words.lo != 7 || b.words.hi != 0xfedcba9876543210ULL) return 3;
    if (c.words.lo != 0 || c.words.hi != 0x3fff800000000000ULL) return 4;
    if (d.words.lo != 0 || d.words.hi != 0x4000800000000000ULL) return 5;
    return 0;
}
