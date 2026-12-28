/* A `T (*v)[n]` parameter keeps its runtime row bound, like `T v[][n]`. */
#include <stdio.h>

static int element(int n, int (*v)[n]) { return v[1][2]; }
static int sizes(int n, int (*v)[n]) { return (int)(sizeof *v + sizeof v[0]); }
static int step(int n, int (*v)[n]) {
    v++;
    return (*v)[2];
}
static int rows(int n, int (*v)[n]) {
    int (*w)[n] = v + 2;
    return (int)(w - v) * 100 + (*(v + 1))[3];
}
/* The bound is evaluated once, at entry. */
static int entry_bound(int n, int (*v)[n]) {
    n += 10;
    return (int)sizeof *v + v[2][0];
}
__attribute__((noinline)) static int expr_bound(int n, double (*const v)[2 * n]) {
    return (int)sizeof *v + (int)v[1][1];
}

int main(void) {
    int a[3][4] = {{0, 1, 2, 3}, {4, 5, 6, 7}, {8, 9, 10, 11}};
    double d[2][4] = {{0}, {1, 9}};
    printf("%d %d %d\n", element(4, a), sizes(4, a), step(4, a));
    printf("%d %d %d\n", rows(4, a), entry_bound(4, a), expr_bound(2, d));
    return 0;
}
