/* Sprint 1564: load forwarding kept treating two temps as copies after one
 * was redefined, so p->type read the local copy instead (32-bit, -O2). */
#include <stdio.h>

struct S { int type; int a[3]; struct S *next; double d; _Complex double z; };
struct T { int x; int y; };

static int copy_then_read(void *q) {
    struct S *p = q;
    struct S c = *p;
    c.type += 1;
    struct S *r = &c;
    return r->type + p->type;
}

__attribute__((noinline)) static int two_copies(struct T *p, struct T *o) {
    struct T c = *p;
    c.x += 10;
    c.y += 20;
    struct T *r = &c;
    int a = r->x, b = p->x;
    *o = c;
    return a * 10000 + b * 100 + r->y - p->y;
}

int main(void) {
    struct S s = {6, {1, 2, 3}, 0, 1.5, 0};
    struct T t = {3, 4}, o = {0, 0};
    printf("%d %d\n", copy_then_read(&s), s.type);
    int v = two_copies(&t, &o);
    printf("%d %d %d\n", v, o.x, o.y);
    return 0;
}
