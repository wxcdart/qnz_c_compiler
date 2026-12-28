/* Trailing _Atomic in type names, and array arms of ?: in type queries. */
#include <stdio.h>

struct T { int a, b; };
typedef struct { int a, b; } U;

static int atomics(void) {
    int x = 3;
    struct T v = {1, 2};
    return (int)sizeof(struct T _Atomic) == 8 && (int)sizeof(U _Atomic) == 8 &&
           (int)_Alignof(struct T _Atomic) == 8 && (int)_Alignof(int _Atomic) == 4 &&
           (int)sizeof(int _Atomic) == 4 && *(int _Atomic *)&x == 3 &&
           (struct T _Atomic *)0 == 0 && ((struct T const *)&v)->b == 2;
}

static int arrays(void) {
    int c = 1, a[5] = {7}, b[5] = {0};
    char wide[10] = {0};
    static int fixed = sizeof(1 ? "abcdefghij" : "x");
    __typeof__(c ? a : b) p = a;
    return sizeof(c ? a : b) == sizeof(int *) && sizeof(c ? a : 0) == sizeof(int *) &&
           sizeof(c ? wide : wide) == sizeof(char *) && fixed == sizeof(char *) &&
           sizeof p == sizeof(int *) && p[0] == 7 && (c ? a : b)[0] == 7;
}

int main(void) {
    printf("%d %d\n", atomics(), arrays());
    return 0;
}
