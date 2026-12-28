/* Sprint 1068: a tag declared in an inner block is a new type that hides the
 * outer one only until the block ends (C11 6.2.1p4).  Returns the number of
 * the first failed check. */
#include <stddef.h>
#define CHECK(n, e) do { if (!(e)) return (n); } while (0)
typedef struct S { int a; } TS;
struct S g = {1};

static int local_tag(void) {
    struct S { double d[3]; } x = {{1, 2, 3}};
    struct S *q = &x;
    return sizeof *q == 3 * sizeof(double) && q->d[2] == 3;
}
static int outer_tag(struct S *s) { return s->a == 1 && sizeof(struct S) == sizeof(int); }

int main(void) {
    CHECK(1, local_tag() && outer_tag(&g));
    {
        typedef struct S { char c[5]; } TS;
        TS x = {"hi"};
        struct S *p = &x;
        CHECK(2, sizeof(TS) == 5 && sizeof *p == 5 && p->c[1] == 'i' && offsetof(struct S, c) == 0);
    }
    TS y = {3};
    struct S *q = &y;
    CHECK(3, sizeof(struct S) == sizeof(int) && q->a == 3);
    {
        struct S { struct S *self; int v; } n;
        n.v = 4;
        n.self = &n;
        CHECK(4, n.self->self->v == 4 && sizeof n == 2 * sizeof(void *));
        {
            struct S { char k; } m = {'k'};
            CHECK(5, sizeof(struct S) == 1 && m.k == 'k');
        }
        CHECK(6, n.self->v == 4 && sizeof(struct S) == sizeof n);
    }
    {
        struct S;
        struct S { short s[3]; } f = {{1, 2, 3}};
        CHECK(7, sizeof f == 6 && f.s[2] == 3);
    }
    {
        struct S v = {8};
        CHECK(8, v.a == 8 && sizeof(struct S) == sizeof(int));
    }
    for (int k = 0; k < 2; k++) {
        struct S { char c[11]; } z = {"ab"};
        CHECK(9, sizeof z == 11 && z.c[1] == 'b');
    }
    return 0;
}
