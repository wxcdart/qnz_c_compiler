#include <stdio.h>
/* Sprint 428: >16-byte struct copies from a non-local source (call result,
 * dereferenced pointer, global) and the return of a global struct. Every copy
 * must reproduce all six words on 32-bit targets. */
struct S { int a[6]; };
struct S g = {{11, 12, 13, 14, 15, 16}};
struct S gr = {{21, 22, 23, 24, 25, 26}};
__attribute__((noinline)) struct S mk(void) { struct S s = {{1, 2, 3, 4, 5, 6}}; return s; }
__attribute__((noinline)) struct S retg(void) { return gr; }
__attribute__((noinline)) struct S retp(struct S *p) { return *p; }
struct U { int a[7]; };
struct U gu = {{31, 32, 33, 34, 35, 36, 37}};
__attribute__((noinline)) struct U retu(void) { return gu; }
static void show(const char *n, struct S *p) {
    printf("%s:", n);
    for (int i = 0; i < 6; i++) printf(" %d", p->a[i]);
    printf("\n");
}
int main(void) {
    struct S t = mk();
    show("call", &t);
    struct S *p = &g;
    struct S u = *p;
    show("deref", &u);
    struct S v = g;
    show("global", &v);
    struct S r = retg();
    show("retglobal", &r);
    struct S q = retp(&g);
    show("retptr", &q);
    struct U w = retu();
    struct U x = gu;
    printf("u7:");
    for (int i = 0; i < 7; i++) printf(" %d/%d", w.a[i], x.a[i]);
    printf("\n");
    return 0;
}
