/* `->` through a pointer member of a local struct whose members were
 * replaced by separate slots read the unused contiguous object. */
#include <stdio.h>

struct In { int x; double d; };
struct Node { int v; int a[3]; struct Node *next; struct In in; unsigned b : 5; float f; };
struct Hold { struct Node *p; int k; struct Node *q; };

int main(void) {
    struct Node n2 = {9, {4, 5, 6}, 0, {1, 2.0}, 0, 0.0f};
    struct Node n1;
    struct Hold h;
    n1.v = 7;
    n1.a[0] = 1;
    n1.a[1] = 2;
    n1.a[2] = 3;
    n1.next = &n2;
    h.p = &n1;
    h.q = &n2;
    h.k = 1;
    printf("%d %d\n", h.p->v, h.p->next->v);
    h.p->v = 11;
    h.p->v += 2;
    h.p->v++;
    h.q->a[h.k] = 50;
    printf("%d %d %d\n", n1.v, h.p->a[2], n2.a[1]);
    int *pv = &h.p->next->v;
    *pv = 12;
    h.p->next = 0;
    printf("%d %d %d\n", n2.v, n1.next == 0, h.q->v + h.k);
    struct In src = {21, 2.5};
    h.p->in = src;
    h.p->b = 17;
    h.p->f = 1.5f;
    h.p->in.x <<= 1;
    printf("%d %.1f %u %.1f %d\n", h.p->in.x, h.p->in.d, h.p->b, h.p->f, h.p[0].v);
    return 0;
}
