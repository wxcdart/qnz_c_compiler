#include <stdatomic.h>

typedef unsigned __int128 u128;

void provider_store(void *addr, unsigned long long word) {
    u128 value = (u128)word << 64 | ~word;
    __atomic_store((u128 *)addr, &value, memory_order_release);
}

int provider_load(const void *addr) {
    u128 value;
    __atomic_load((const u128 *)addr, &value, memory_order_acquire);
    return (unsigned long long)(value >> 64) == ~(unsigned long long)value;
}
