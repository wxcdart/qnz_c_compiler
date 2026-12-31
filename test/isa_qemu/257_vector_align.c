/* Sprint 1502: GCC caps vector alignment at 8 on AArch32 and 16 on AArch64
 * and RISC-V; x86-64 aligns to the size. Layout and record passing follow. */
#include <stddef.h>
#include <stdio.h>

typedef int v4si __attribute__((vector_size(16)));
typedef int v8si __attribute__((vector_size(32)));
struct rec { char c; v4si v; int t; };
struct wide { char c; v8si v; };

__attribute__((noinline)) static int take(int a, struct rec r, int b) {
    return a * 10000 + r.c * 1000 + r.v[3] * 100 + r.t * 10 + b;
}

int main(void) {
    static struct rec g = {1, {1, 2, 3, 4}, 5};
    struct rec l = g;
    printf("%d %d %d %d %d %d\n", (int)_Alignof(v4si), (int)sizeof(struct rec),
           (int)offsetof(struct rec, v), (int)sizeof(struct wide),
           (int)offsetof(struct wide, v), take(2, l, 6));
    return 0;
}
