/* _Float16 through nested functions (direct and by pointer) and a returned
 * call result at -O1 and above (Sprint 1478). */
#include <stdio.h>

typedef _Float16 T;

static __attribute__((noinline)) T mk(int s) { return (T)s; }
static __attribute__((noinline)) T pass(int s) { return mk(s); }
static __attribute__((noinline)) int apply(T (*g)(T, int, T), int k) {
    return (int)g((T)k, k, (T)3);
}

int main(void) {
    volatile int cap = 100;
    T nest(T a, int n, T b) { return (T)((int)a + n + (int)b + cap); }
    T (*volatile p)(int) = pass;
    printf("%d %d %d %d\n", (int)pass(40), (int)p(7), (int)nest((T)1, 2, (T)3),
           apply(nest, 5));
    return 0;
}
