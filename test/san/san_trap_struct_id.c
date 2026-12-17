/* The conditional ID update must still trap on signed increment overflow. */
#include <limits.h>
#include <stdint.h>

typedef struct { uint64_t x, y; int id, flags; } P;

__attribute__((noinline)) static void step(P *p, int n) {
    for (int i = 0; i < n; ++i) {
        p[i].x += p[i].y;
        p[i].y ^= p[i].x >> 3;
        if (p[i].flags & 1) ++p[i].id;
    }
}

static volatile int max_id = INT_MAX;

int main(void) {
    P row = { 3, 7, max_id, 0 };
    step(&row, 1);
    row.flags = 1;
    step(&row, 1);
    return 0;
}
