/* Nested functions called through a pointer with _Float16 arguments past the
 * FP argument registers: the trampoline classifies halves as FP (Sprint 1493). */
#include <stdio.h>

typedef double D;

static int call(int (*g)(D, D, D, D, D, D, D, _Float16, D, _Float16)) {
    return g(1, 2, 3, 4, 5, 6, 7, 40, 2.5, 41);
}
static int call2(int (*g)(D, D, D, D, D, D, D, D, _Float16)) {
    return g(1, 2, 3, 4, 5, 6, 7, 8, 9);
}

int main(void) {
    volatile int cap = 1000;
    int g(D a, D b, D c, D d, D e, D f, D h, _Float16 x, D y, _Float16 z) {
        return cap + (int)x * 100 + (int)(y * 10) * 1000 + (int)z;
    }
    int g2(D a, D b, D c, D d, D e, D f, D h, D i, _Float16 x) { return cap + (int)x; }
    printf("%d %d\n", call(g), call2(g2));
    return 0;
}
