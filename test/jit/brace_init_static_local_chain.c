/* Sprint 854: a static-local array of pointers referenced only from
 * another static local (decay form) segfaulted raw -O2/-O3.  The IPO
 * dead-global stripper did not mark kind-4 (in-TU static local) data
 * reloc targets live except on the text path, so the array was
 * eliminated and its own pointer relocs dropped, leaving zeroed slots.
 * JIT and text-AOT passed; raw-AOT and -flto crashed. */
#include <stdio.h>

struct Holder { int **q; };

static int via_fn(void) {
    static int x = 7;
    static int *p[] = { &x };
    static int **q = p;
    return *q[0];
}

int main(void) {
    int fails = 0;
    static int x = 7, y = 9;         /* multi-declarator statics */
    static int *p[] = { &x, &y };
    static int **q = p;              /* decay form */
    static int **r[] = { p };        /* brace element form */
    static struct Holder h = { p };  /* struct member form */
    static int ***s = &q;            /* two-level chain */
    static int **t = &p[0];          /* element address form */
    static int **u = p + 1;          /* decay plus offset */
    static int **v = &p[1] - 1;      /* element address minus offset */
    static int ***w = &h.q;           /* member address form */

    if (*q[0] != 7) fails++;
    if (*q[1] != 9) fails++;
    if (*r[0][0] != 7) fails++;
    if (*r[0][1] != 9) fails++;
    if (*h.q[0] != 7) fails++;
    if (*h.q[1] != 9) fails++;
    if (**s[0] != 7) fails++;
    if (*t[0] != 7) fails++;
    if (*t[1] != 9) fails++;
    if (**u != 9) fails++;
    if (*v[0] != 7) fails++;
    if (**w[0] != 7) fails++;
    if (via_fn() != 7) fails++;
    if (via_fn() != 7) fails++;

    /* Writes through the chain persist in the static locals. */
    *q[0] = 11;
    if (x != 11) fails++;
    if (*p[0] != 11) fails++;
    if (*h.q[0] != 11) fails++;

    printf("fails=%d\n", fails);
    return fails;
}
