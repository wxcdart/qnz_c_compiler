/* `({ ... })` as the operand of sizeof, typeof and __auto_type. */
#include <stdio.h>

#define MAX(a, b) ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); _a > _b ? _a : _b; })

struct P { short s; long long w; };

static int sizes(void) {
    struct P p = {1, 2};
    int a = 1;
    int n = (int)sizeof(({ long long z = 1; z; }));
    int m = (int)sizeof ({ char z = 1; z + 1; });
    int k = (int)sizeof(({ a + 1L; }));
    int member = (int)sizeof(({ p; }).w);
    int cast = (int)sizeof(({ (short)a; }));
    int nested = (int)sizeof(({ int q = 1; ({ double d = q; d; }); }));
    return n == 8 && m == 4 && k == (int)sizeof(long) && member == 8 && cast == 2 && nested == 8;
}

static int types(void) {
    int a = 1;
    __typeof__(({ float f = 1; f; })) x = 2;
    __auto_type y = ({ double d = a; d + 0.5; });
    return sizeof x == 4 && sizeof y == 8 && y == 1.5;
}

static int macros(void) {
    long x = 1;
    int y = 2, z = 3;
    int _a = 40, q = 7;
    long top = MAX(x, MAX(y, z));
    /* Names declared inside an unevaluated operand stay inside it. */
    (void)sizeof(({ char q = 0; char _a = 0; q + _a; }));
    return top == 3 && sizeof(MAX(x, MAX(y, z))) == sizeof(long) && _a == 40 && q == 7 &&
           sizeof q == 4;
}

int main(void) {
    printf("%d %d %d\n", sizes(), types(), macros());
    return 0;
}
