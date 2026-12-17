/* Sprint 679: extra effects and mutable field types must not be replaced
 * by the closed LP64 cursor. Positive signed and unsigned shapes, sentinels
 * and null zero-trip checks are in 97_struct_conditional_addr.c. */
#include <stdint.h>
#include <stdio.h>

typedef struct { uint64_t x, y; int id, flags; } P;
typedef struct { volatile uint64_t x; uint64_t y; int id, flags; } V;
static volatile int trips = 4;

__attribute__((noinline)) void struct_volatile(V *p, int n) {
    for (int i = 0; i < n; ++i) {
        p[i].x += p[i].y;
        p[i].y ^= p[i].x >> 3;
        if (p[i].flags & 1) ++p[i].id;
    }
}

static __attribute__((noinline)) void mutate(P *p) { p->x += 8; }

__attribute__((noinline)) void struct_escape(P *p, int n) {
    for (int i = 0; i < n; ++i) {
        p[i].x += p[i].y;
        mutate(p + i);
        p[i].y ^= p[i].x >> 3;
        if (p[i].flags & 1) ++p[i].id;
    }
}

__attribute__((noinline)) void struct_unsigned_bound(P *p, unsigned n) {
    for (int i = 0; i < n; ++i) {
        p[i].x += p[i].y;
        p[i].y ^= p[i].x >> 3;
        if (p[i].flags & 1) ++p[i].id;
    }
}

int main(void) {
    P p[6], u[6];
    V v[6];
    for (int i = 0; i < 6; ++i) {
        p[i] = (P){(uint64_t)(10 * i), 5, 102, 1 + i};
        u[i] = p[i];
        v[i].x = (uint64_t)(10 * i);
        v[i].y = 5;
        v[i].id = 102;
        v[i].flags = 1 + i;
    }
    struct_escape(p, trips);
    struct_unsigned_bound(u, (unsigned)trips);
    struct_volatile(v, trips);
    for (int i = 0; i < 6; ++i) {
        uint64_t x = (uint64_t)(10 * i), y = 5, escaped = x;
        int id = 102;
        if (i < 4) {
            x += 5;
            escaped = x + 8;
            y ^= x / 8;
            id += (1 + i) & 1;
        }
        if (p[i].x != escaped || p[i].y != (i < 4 ? 5 ^ (escaped / 8) : 5) ||
            p[i].id != id || p[i].flags != 1 + i) return 1;
        if (u[i].x != x || u[i].y != y || u[i].id != id || u[i].flags != 1 + i) return 2;
        if (v[i].x != x || v[i].y != y || v[i].id != id || v[i].flags != 1 + i) return 3;
    }
    puts("struct scalar refusals ok");
    return 0;
}
