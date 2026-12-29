/* A static &&label table belongs to the function being parsed, even after a
 * nested function has been declared. */
#include <stdio.h>

static int plain(int k) {
    static const void *to[] = { &&a, &&b };
    static int diff[] = { &&b - &&a };
    goto *to[k];
a:
    return diff[0] != 0 ? 1 : -1;
b:
    return 2;
}

int main(void) {
    int bias = 0;
    int add(int v) { return v + bias; }

    int i = 0;
    static const void *to[] = { &&again, &&out };
again:
    if (++i < 3) goto *to[0];
    goto *to[1];
out:;

    int inner(int k) {
        static const void *u[] = { &&x, &&y };
        goto *u[k];
    x:
        return 10;
    y:
        return 20;
    }

    static const void *w[] = { &&p, &&q };
    goto *w[1];
p:
    return 9;
q:;

    static int off[] = { &&l1 - &&l1 };
    int j = 0;
l1:
    if (++j < 2) goto *(&&l1 + off[0]);

    if (i != 3 || j != 2 || add(1) != 1 || inner(0) != 10 || inner(1) != 20 || plain(0) != 1 || plain(1) != 2) {
        printf("%d %d %d %d %d %d %d\n", i, j, add(1), inner(0), inner(1), plain(0), plain(1));
        return 1;
    }
    return 0;
}
