#include "types.h"
static P mem[12] __attribute__((aligned(16)));
extern void step(P *, int);
#if STRUCT_UNSIGNED
#define INITIAL(i) (UINT64_MAX - 3 - (i))
#else
#define INITIAL(i) ((int64_t)(i) - 30)
#endif

int run(void) {
    for (int align = 0; align < 2; ++align) {
        P *s = mem + align;
        if (((uintptr_t)s & 15) != (unsigned)(align * 8)) return 21;
        for (int i = 0; i < 12; ++i) {
            mem[i].x = INITIAL(i);
            mem[i].y = 6 * i;
            mem[i].flags = i;
            mem[i].id = -i;
        }
        step(0, 0);
        step(0, -9);
        step(s, 9);
        for (int i = 0; i < 12; ++i) {
            Word x = INITIAL(i), y = 6 * i;
            int id = -i;
            if (i >= align && i < align + 9) {
                x += y;
#if STRUCT_UNSIGNED
                y ^= x / 8;
#else
                y ^= x >= 0 ? x / 8 : -((-x + 7) / 8);
#endif
                if (i & 1) ++id;
            }
            if (mem[i].x != x || mem[i].y != y || mem[i].flags != i || mem[i].id != id) return 40 + i;
        }
    }
    return 0;
}
