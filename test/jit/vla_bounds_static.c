/* At -O2 a static function body is cloned before it is lowered.  The runtime
 * bounds held in local types must move with it. */
#include <stdio.h>

static int cols = 4;

static void after_row_typedef(int m) {
    typedef int Row[m + 1];
    m = 0;
    int b[cols][cols];
    b[2][1] = 21;
    printf("%d %d %d %d\n", (int)sizeof(Row), (int)sizeof b, b[2][1], m);
}

static void bounds_from_elements(int m) {
    typedef int Row[m];
    int b[m][cols + 1];
    b[2][4] = 5;
    typedef char Name[m][b[2][4]];
    printf("%d %d %d %d\n", (int)sizeof(Row), (int)sizeof b, (int)sizeof(Name), b[2][4]);
}

static void after_loop(int n) {
    int k = 0;
    for (int i = 0; i < n; i++) k += i;
    int b[n][n];
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) b[i][j] = i * 10 + j;
    printf("%d %d %d\n", k, b[2][1], (int)sizeof b);
}

int main(void) {
    after_row_typedef(3);
    bounds_from_elements(3);
    after_loop(cols);
    return 0;
}
