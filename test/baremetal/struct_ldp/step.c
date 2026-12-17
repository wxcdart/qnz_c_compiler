#include "types.h"

__attribute__((noinline)) void step(P *p, int n) {
    for (int i = 0; i < n; ++i) {
        p[i].x += p[i].y;
        p[i].y ^= p[i].x >> 3;
        if (p[i].flags & 1) ++p[i].id;
    }
}
