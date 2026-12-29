/* A label difference is a constant in a scalar static initializer too.
 * Each stored value is checked by jumping with it, because a compiler may
 * place two labels at one address. */
#include <stdio.h>

static int hop(int k) {
    static int d = &&b - &&a;
    static long f = &&b - &&a;
    static long g = (long)(&&b - &&a);
    static int h = (&&b - &&a), i = &&a - &&b;
    static int e[1] = { &&b - &&a };
    void *to = (char *)&&a + (k == 0 ? d : k == 1 ? (int)f : k == 2 ? (int)g
                              : k == 3 ? h : k == 4 ? -i : e[0]);
    volatile int hits = 0;
    goto *to;
a:
    hits += 1;
b:
    hits += 10;
    return hits;
}

int main(void) {
    for (int k = 0; k < 6; k++)
        if (hop(k) != 10) {
            printf("case %d gave %d\n", k, hop(k));
            return 1;
        }
    puts("ok");
    return 0;
}
