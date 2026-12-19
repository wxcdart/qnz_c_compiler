#include <stdatomic.h>

_Static_assert(memory_order_relaxed == __ATOMIC_RELAXED, "relaxed");
_Static_assert(memory_order_consume == __ATOMIC_CONSUME, "consume");
_Static_assert(memory_order_acquire == __ATOMIC_ACQUIRE, "acquire");
_Static_assert(memory_order_release == __ATOMIC_RELEASE, "release");
_Static_assert(memory_order_acq_rel == __ATOMIC_ACQ_REL, "acq_rel");
_Static_assert(memory_order_seq_cst == __ATOMIC_SEQ_CST, "seq_cst");

static atomic_int lock;

static int try_lock(memory_order order) {
    if (atomic_exchange_explicit(&lock, 1, order) != 0) return 0;
    return atomic_load_explicit(&lock, memory_order_relaxed) == 1;
}

int main(void) {
    if (!try_lock(memory_order_acquire)) return 1;
    if (try_lock(memory_order_acquire)) return 2;
    atomic_store_explicit(&lock, 0, memory_order_release);
    if (!try_lock(memory_order_acq_rel)) return 3;
    atomic_store_explicit(&lock, 0, memory_order_seq_cst);
    return atomic_load_explicit(&lock, memory_order_consume) != 0;
}
