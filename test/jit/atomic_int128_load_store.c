/* 16-byte stdatomic load/store must neither truncate nor lose side effects. */
#include <stdatomic.h>

#if defined(__x86_64__)
static unsigned order_calls;
static _Atomic unsigned __int128 global_value;

static memory_order next_order(memory_order order) {
    ++order_calls;
    return order;
}
#endif

int main(void) {
#if defined(__x86_64__)
    _Atomic __int128 local;
    __int128 signed_value = -((__int128)1 << 96) + 987;
    atomic_store_explicit(&local, signed_value, next_order(memory_order_release));
    if (atomic_load_explicit(&local, next_order(memory_order_acquire)) != signed_value)
        return 1;
    unsigned __int128 unsigned_value = ((unsigned __int128)0xfedcba9876345120ULL << 64)
                                       | 0x1298afbcdeadbeefULL;
    atomic_store(&global_value, unsigned_value);
    if (atomic_load(&global_value) != unsigned_value) return 2;
    if (order_calls != 2) return 3;
    atomic_store_explicit(&global_value, 0, memory_order_relaxed);
    if (atomic_load_explicit(&global_value, memory_order_relaxed) != 0) return 4;
#endif
    return 0;
}
