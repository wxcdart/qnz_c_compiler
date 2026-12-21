/* Sprint 922: ARM-mode word CAS operand and result aliasing.
 * isa-skip: x86_64 aarch64 riscv32 riscv64
 */
#include <stdatomic.h>

static unsigned word;
static _Atomic unsigned c11_word;

__attribute__((noinline)) static int check_gnu(unsigned first, unsigned then)
{
    unsigned expected = 0;
    if (!__atomic_compare_exchange_n(&word, &expected, first, 0,
                                     __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST) ||
        word != first || expected != 0) return 1;
    expected = first ^ 1;
    if (__atomic_compare_exchange_n(&word, &expected, then, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) ||
        word != first || expected != first) return 2;
    if (!__atomic_compare_exchange_n(&word, &expected, then, 0,
                                     __ATOMIC_RELEASE, __ATOMIC_RELAXED) ||
        word != then || expected != first) return 3;
    return 0;
}

__attribute__((noinline)) static int check_sync(unsigned current, unsigned replacement)
{
    if (__sync_val_compare_and_swap(&word, current ^ 1, replacement) != current ||
        word != current) return 4;
    if (!__sync_bool_compare_and_swap(&word, current, replacement) ||
        word != replacement) return 5;
    if (__sync_bool_compare_and_swap(&word, current, 0) ||
        word != replacement) return 6;
    if (__sync_val_compare_and_swap(&word, replacement, current) != replacement ||
        word != current) return 7;
    return 0;
}

int main(void)
{
    volatile unsigned a = 0x81a2b3c4U, b = 0xd5e6f708U;
    int rc = check_gnu(a, b);
    if (rc) return rc;
    rc = check_sync(b, a);
    if (rc) return rc;
    unsigned expected = b;
    if (atomic_compare_exchange_strong_explicit(&c11_word, &expected, a,
                                                 memory_order_acq_rel, memory_order_acquire) ||
        expected != 0 || c11_word != 0) return 8;
    if (!atomic_compare_exchange_strong(&c11_word, &expected, b) ||
        expected != 0 || c11_word != b) return 9;
    return 0;
}
