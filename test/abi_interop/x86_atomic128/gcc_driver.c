/* Compile this side with GCC so one thread always uses GCC/libatomic. */
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sys/mman.h>

typedef unsigned __int128 u128;
extern void provider_store(void *, unsigned long long);
extern int provider_load(const void *);
static _Atomic u128 storage;

static void *writer(void *mixed) {
    for (unsigned i = 0; i < 200000; ++i) {
        unsigned long long word = i & 1 ? 0x27f14cac73d75913ULL : 0x8127127ca76df8e1ULL;
        if (mixed) provider_store(&storage, word);
        else atomic_store_explicit(&storage, ((u128)word << 64) | ~word, memory_order_release);
    }
    return 0;
}

static int mixed_run(int provider_writes) {
    pthread_t thread;
    atomic_store(&storage, (u128)0x123456789abcdef0ULL << 64 | 0xedcba9876543210fULL);
    if (pthread_create(&thread, 0, writer, provider_writes ? &thread : 0)) return 1;
    int ok = 1;
    for (unsigned i = 0; i < 200000; ++i) {
        if (provider_writes) {
            u128 value = atomic_load_explicit(&storage, memory_order_acquire);
            ok &= (unsigned long long)(value >> 64) == ~(unsigned long long)value;
        } else {
            ok &= provider_load(&storage);
        }
    }
    return pthread_join(thread, 0) || !ok;
}

static int readonly_run(void) {
    if (!__builtin_cpu_supports("avx")) {
        puts("read-only test skipped (no AVX)");
        return 0;
    }
    void *addr = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (addr == MAP_FAILED) return 1;
    provider_store(addr, 0x27f14cac73d75913ULL);
    if (mprotect(addr, 4096, PROT_READ)) return 2;
    int ok = provider_load(addr);
    if (munmap(addr, 4096) || !ok) return 3;
    puts("read-only test passed");
    return 0;
}

int main(void) {
    if (mixed_run(0)) return 1;
    if (mixed_run(1)) return 2;
    if (readonly_run()) return 3;
    return 0;
}
