/* A parenthesized string literal initializes a char array, narrow ?: arms
 * promote, `*p` is sized from the saved row bound, and an atomic aggregate
 * reports the alignment its layout uses. */
#include <stddef.h>
#include <stdio.h>

struct S { char m[8]; int k; };
static char g[] = ("abc");
static struct S gs = { ("hey"), 5 };
#pragma pack(push, 1)
struct P { char c; int i; };
#pragma pack(pop)
struct Q { char c; int i; };
struct T { char c[8]; };
struct U { short s[2]; };

static int param_row(int n, int (*v)[n]) {
    int (*p)[n] = v;
    n = 99;
    return (int)(sizeof *p * 100 + sizeof *v);
}

int main(void) {
    char b[] = ("hi");
    char c[8] = (("yo"));
    static char d[] = ("static");
    struct S ls = { ("q"), 2 };
    printf("%d %d %d %d\n", (int)sizeof g, (int)sizeof b, (int)sizeof c, (int)sizeof d);
    printf("%s %s %s %s %s %d %d\n", g, b, c, gs.m, ls.m, gs.k, ls.k);
    printf("%d %d\n", (int)sizeof(struct P), (int)sizeof(struct Q));

    int q = 1;
    char ch = -1;
    short sh = 2;
    unsigned char uc = 200;
    printf("%d %d %d %d\n", (int)sizeof(q ? ch : ch), (int)sizeof(q ? sh : sh),
           (int)sizeof(q ? uc : uc), _Generic(q ? ch : ch, int: 1, default: 0));

    printf("%d %d %d\n", (int)_Alignof(_Atomic struct T), (int)_Alignof(_Atomic(struct U)),
           (int)offsetof(struct { char a; _Atomic struct T t; }, t));

    int n = 3;
    int x[2][n];
    int (*p)[n] = x;
    n = 10;
    printf("%d %d %d %d\n", (int)sizeof *p, (int)sizeof(*p), (int)sizeof *x,
           (int)(sizeof(*p) / sizeof((*p)[0])));
    int z[2][3];
    printf("%d\n", param_row(3, z));
    return 0;
}
