/* isa-skip: aarch32 thumb (GCC reference returns every lane of a half HFA in s0)
 * Half HFA arguments and results through a function pointer (Sprint 1473). */
#include <stdio.h>

typedef struct { _Float16 a, b, c; } H3;

static H3 rot(H3 x) { H3 r = {x.b, x.c, x.a}; return r; }

int main(void) {
    H3 t = {3, 4, 5};
    H3 (*volatile f)(H3) = rot;
    H3 u = f(t);
    printf("%d %d %d\n", (int)u.a, (int)u.b, (int)u.c);
    return 0;
}
