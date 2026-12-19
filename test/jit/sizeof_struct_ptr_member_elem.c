#include <stdio.h>

struct S {
    char *cp;
    short *sp;
    int *ip;
    double *dp;
    char *a, *b;
};

union U {
    char *cp;
    int *ip;
};

int main(void) {
    struct S s;
    struct S *p = &s;
    union U u;
    union U *up = &u;
    if (sizeof(p->cp[0]) != 1) return 1;
    if (sizeof(p->sp[0]) != 2) return 2;
    if (sizeof(p->ip[0]) != 4) return 3;
    if (sizeof(p->dp[0]) != 8) return 4;
    if (sizeof(p->a[0]) != 1 || sizeof(p->b[0]) != 1) return 5;
    if (sizeof(up->cp[0]) != 1 || sizeof(up->ip[0]) != 4) return 6;
    return 0;
}
