/* Pointer arithmetic on runtime-sized rows steps by the row size, both on a
 * named array and on a local row pointer (C11 6.5.6, 6.7.6.2p5). */
#include <stdio.h>

static int cols = 4;

static int row_of(int r, int c, int v[r][c]) {
    int *p = *(v + 1);
    (void)r;
    v += 2;
    v -= 1;
    return p[2] * 100 + v[0][3];
}

static void typedef_rows(int m, void *mem) {
    typedef int Row[m + 1];
    m = 0; /* the bound was fixed by the typedef */
    Row *r = mem, *s = r + 2;
    int n = (int)(s - r);
    int first = r[1][0];
    int second = s[0][1];
    r++;
    printf("%d %d %d %d\n", n, first, second, r[0][1]);
}

static void local_rows(void) {
    int b[cols][cols];
    printf("%d %d\n", (int)((b + 1) - b), (int)((b + 2) - b));
}

static void param_rows(int r, int c, int v[r][c]) {
    int (*p)[c] = v + 1;
    p++;
    printf("%d %d %d\n", p[0][0], (*(v + 2))[1], (int)(p - v));
    v++;
    printf("%d %d\n", v[0][1], (int)((v + 1) - v));
}

int main(void) {
    int m = cols;
    int a[5][m];
    for (int i = 0; i < 5; i++)
        for (int j = 0; j < m; j++) a[i][j] = i * 10 + j;

    int (*p)[m] = a, (*q)[m] = a + 3;
    printf("%d %d %d\n", (*(a + 2))[3], (int)(q - p), q > p);
    p++;
    printf("%d", p[0][1]);
    p += 2;
    printf(" %d", (*p)[2]);
    p--;
    printf(" %d", **p);
    p -= 1;
    printf(" %d %d\n", p[1][3], (p + 1)[0][1]);
    int (*old)[m] = p++;
    printf("%d %d", old[0][1], p[-1][0]);
    printf(" %d", (++p)[0][0]);
    printf(" %d\n", (p--)[0][0]);

    m = 2; /* the bound was fixed when `p` was declared */
    printf("%d ", p[2][3]);
    m = 4;
    printf("%d\n", (int)sizeof(*p));
    p = &a[1];
    printf("%d %d\n", p[1][2], (int)(&a[3] - p));
    for (int (*r)[cols] = a; r < a + 5; r++) printf("%d ", r[0][0]);
    printf("\n");
    p[0][0] = 77;
    printf("%d\n", a[1][0]);
    param_rows(5, cols, a);
    printf("%d\n", row_of(5, cols, a));
    typedef_rows(3, a);
    local_rows();
    return 0;
}
