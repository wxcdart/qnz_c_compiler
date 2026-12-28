/* A parameter may hide a typedef name or an enumeration constant.  Inlining
 * such a function at -O2 must still pass the argument to it. */
#include <stdio.h>

typedef int T;
enum { LIMIT = 100 };

static int typedef_name(int x, int T) { return T * 10 + x; }

static int enumerator(int x, int LIMIT) { return LIMIT * 10 + x; }

static inline int both(int T, int LIMIT) { return T - LIMIT; }

int main(void) {
    printf("%d %d %d\n", typedef_name(1, 3), enumerator(2, 4), both(9, 5));
    T after = LIMIT;
    printf("%d\n", after);
    return 0;
}
