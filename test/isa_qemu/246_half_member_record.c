/* Records with _Float16 members are SSE class on x86-64 and must survive
 * isa-skip: aarch32 thumb (half records crash there; separate open bug)
 * fixed arguments and returns (Sprint 1472). */
#include <stdio.h>

typedef struct { _Float16 a, b; } H2;
typedef struct { _Float16 a, b, c; } H3;
typedef struct { float a; _Float16 b; } FH;

static H2 swap(H2 x) { H2 r = {x.b, x.a}; return r; }

static void show(H2 p, int n, H3 q, double d, FH r) {
    printf("%d %d %d %d %d %d %d %d\n", (int)p.a, (int)p.b, n, (int)q.a, (int)q.c, (int)d,
           (int)r.a, (int)r.b);
}

int main(void) {
    H2 h = {1, 2};
    H3 t = {3, 4, 5};
    FH f = {6, 7};
    show(swap(h), 9, t, 8.0, f);
    return 0;
}
