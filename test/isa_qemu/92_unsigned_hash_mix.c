/* Sprint 667: in-register u64 mix, complementary shifts, and fallback. */
#include <limits.h>
#include <stdio.h>

typedef unsigned long long u64;
#define FACTOR 0x9e3779b97f4a7c15ULL

__attribute__((noinline)) u64 mix_exact(u64 h, u64 n) {
    for (u64 i = 0; i < n; i++) {
        h ^= i;
        h *= FACTOR;
        h = (h << 27) | (h >> 37);
        h ^= h >> 31;
    }
    return h;
}

__attribute__((noinline)) u64 mix_edge(u64 h, u64 n) {
    for (u64 i = 0; i < n; i++) {
        h ^= i;
        h *= FACTOR;
        h = (h << 63) | (h >> 1);
        h ^= h >> 1;
    }
    return h;
}

__attribute__((noinline)) u64 mix_near(u64 h, u64 n) {
    for (u64 i = 0; i < n; i++) {
        h ^= i;
        h *= FACTOR;
        h = (h << 27) | (h >> 36);
        h ^= h >> 31;
    }
    return h;
}

__attribute__((noinline)) u64 mix_volatile(volatile u64 h, u64 n) {
    for (u64 i = 0; i < n; i++) {
        h ^= i;
        h *= FACTOR;
        h = (h << 27) | (h >> 37);
        h ^= h >> 31;
    }
    return h;
}

__attribute__((noinline)) static u64 reference(u64 h, u64 n, int l, int r, int k) {
    u64 i = 0;
    while (i != n) {
        u64 x = (h ^ i++) * FACTOR;
        u64 y = (x << l) | (x >> r);
        h = y ^ (y >> k);
    }
    return h;
}

int main(void) {
    u64 states[] = {0, 1, 0x8000000000000000ULL, ULLONG_MAX};
    u64 counts[] = {0, 1, 9, 63};
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            u64 h = states[i], n = counts[j];
            if (mix_exact(h, n) != reference(h, n, 27, 37, 31)) return 1;
            if (mix_edge(h, n) != reference(h, n, 63, 1, 1)) return 2;
            if (mix_near(h, n) != reference(h, n, 27, 36, 31)) return 3;
            if (mix_volatile(h, n) != reference(h, n, 27, 37, 31)) return 4;
        }
    }
    puts("unsigned hash mix ok");
    return 0;
}
