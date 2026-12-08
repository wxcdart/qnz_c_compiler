#include <stdio.h>
/* Sprint 424: a >16-byte struct copied by declaration-init from a local and by
 * assignment (local, global and through a pointer) moved 8-byte chunks with
 * pointer-sized loads and stores, so on riscv32/aarch32 every odd word (offsets
 * 4, 12, 20) was never written. Every copy must reproduce all words. */
struct S { int a[6]; };
struct T { char c[19]; };
struct S g;
struct T gt;
__attribute__((noinline)) void cp(struct S *d, struct S *s) { *d = *s; }
static void show(const char *n, struct S *p) {
    printf("%s:", n);
    for (int i = 0; i < 6; i++) printf(" %d", p->a[i]);
    printf("\n");
}
int main(void) {
    struct S s = {{1, 2, 3, 4, 5, 6}};
    struct S t = s;
    struct S u;
    struct S w;
    u = s;
    g = s;
    cp(&w, &s);
    show("init", &t);
    show("assign", &u);
    show("global", &g);
    show("ptr", &w);
    struct T a;
    for (int i = 0; i < 19; i++) a.c[i] = (char)(i + 1);
    struct T b = a;
    gt = a;
    int bad = 0;
    for (int i = 0; i < 19; i++) if (b.c[i] != i + 1 || gt.c[i] != i + 1) bad++;
    printf("tail bad=%d\n", bad);
    return bad;
}
