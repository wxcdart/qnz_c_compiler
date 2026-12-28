/* An auto or __auto_type declaration hides an outer typedef name or
 * enumeration constant until its scope ends. */
#include <stdio.h>

typedef char T;
typedef int U;
enum { E = 7 };

static int in_block(void) {
    int q = 3, r;
    {
        __auto_type T = 6;
        r = (T) * q;
    }
    T back = 1;
    return r == 18 && back == 1 && (int)sizeof(T) == 1;
}

static int sizes(void) {
    int inner;
    {
        __auto_type T = 2.5;
        inner = (int)sizeof(T);
    }
    return inner == 8 && (int)sizeof(T) == 1;
}

static int enumerator(void) {
    int got;
    {
        __auto_type E = 2;
        got = E;
    }
    return got == 2 && E == 7;
}

static int for_init(void) {
    int q = 2, total = 0;
    for (__auto_type U = 1; U < 4; U++) total += (U) * q;
    U after = 5;
    return total == 12 && after == 5;
}

static int own_initializer(void) {
    __auto_type T = (T)65 + (int)sizeof(T);
    return T == 66;
}

static int nested_function(void) {
    int outer(int k) {
        __auto_type T = k;
        return (T) * 2;
    }
    return outer(21) == 42;
}

int main(void) {
    printf("%d %d %d %d %d %d\n", in_block(), sizes(), enumerator(), for_init(),
           own_initializer(), nested_function());
    return 0;
}
