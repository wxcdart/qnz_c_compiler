/* A partially unrolled loop whose trip count is computed with compares must
 * keep those compares at -O3: the earlier calls leave the flags set. */
#include <stdio.h>

static int sizes(int m) {
    int row[m];
    row[m - 1] = m;
    return (int)sizeof row + row[m - 1];
}

static void sum_then_fill(int n) {
    int k = 0;
    for (int i = 0; i < n; i++) k += i;
    int b[n][n];
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) b[i][j] = i * 10 + j;
    printf("%d %d %d\n", k, b[2][1], (int)sizeof b);
}

static int cols = 4;

int main(void) {
    printf("%d\n", sizes(3));
    sum_then_fill(cols);
    printf("%d\n", sizes(cols + 3));
    sum_then_fill(cols + 3);
    return 0;
}
