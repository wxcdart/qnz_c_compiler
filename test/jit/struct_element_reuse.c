/* Sprint 659: same-element address reuse preserves values and access bounds. */
#include <limits.h>
#include <stdio.h>

typedef struct { long x, y; int id, flags; } P;

__attribute__((noinline)) static void step(P *p, int n) {
    for (int i = 0; i < n; ++i) {
        p[i].x += p[i].y;
        p[i].y ^= p[i].x >> 3;
        if (p[i].flags & 1) p[i].id++;
    }
}

static volatile int zero, low = INT_MIN, count = 8;

int main(void) {
    P a[10], expected[10];
    for (int i = 0; i < 10; ++i) {
        a[i].x = expected[i].x = (i + 1) * 23;
        a[i].y = expected[i].y = (i + 3) * 7;
        a[i].id = expected[i].id = i - 4;
        a[i].flags = expected[i].flags = i % 4;
    }
    step(0, zero);
    step(0, low);
    for (int r = 0; r < 5; ++r) {
        step(a, count);
        for (P *v = expected; v < expected + 8; ++v) {
            long new_x = v->x + v->y;
            v->x = new_x;
            v->y = v->y ^ (new_x >> 3);
            v->id += (v->flags & 1) != 0;
        }
    }
    int ok = 1;
    for (int i = 0; i < 10; ++i) {
        if (a[i].x != expected[i].x || a[i].y != expected[i].y ||
            a[i].id != expected[i].id || a[i].flags != expected[i].flags) ok = 0;
    }
    printf("struct address reuse ok=%d\n", ok);
    return !ok;
}
