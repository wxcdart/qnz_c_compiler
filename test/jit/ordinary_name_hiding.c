/* A block-scope name hides an outer typedef name or enumeration constant
 * until the end of its scope (C11 6.2.1p4). */
#include <stddef.h>
#include <stdio.h>

typedef int T;
typedef int U;
enum { A = 1, B = 2 };

struct S { T T; int A; };

static int scaled(int T, int A) {
    int y = 3;
    return (T) * y + A;
}

static void locals(void) {
    {
        int T = 3, B = 4;
        T = T * 2;
        printf("%d %d %d\n", T, (T) * B, (int)sizeof T);
    }
    T x = 1;
    {
        long T = 5;
        printf("%d %d %d\n", (int)sizeof(T), (int)(T) * 2, B);
    }
    {
        int A = 7;
        struct S s = {.T = A, .A = 9};
        struct S *p = &s;
        printf("%d %d %d %d\n", A, s.T, p->A, (int)offsetof(struct S, A));
    }
    printf("%d %d\n", x, A);
}

static int bounds(void) {
    int A = 3;
    struct { char v[4]; int A : 4; } *unused = 0;
    (void)unused;
    return A;
}

static void inner_declarations(void) {
    {
        enum { A = 5, C = A + 1 };
        int v[A];
        printf("%d %d %d\n", A, C, (int)(sizeof v / sizeof v[0]));
    }
    {
        typedef char T;
        typedef struct { T c[2]; T *T; } U;
        printf("%d %d\n", (int)sizeof(T), (int)sizeof(U));
    }
    for (int T = 0; T < 3; T++) printf("%d", T);
    T k = 8;
    U m = 9;
    printf(" %d %d %d %d\n", k, m, A, (int)sizeof(T));
}

int main(void) {
    printf("%d %d\n", scaled(4, 2), A + B);
    locals();
    inner_declarations();
    printf("%d\n", bounds());
    return 0;
}
