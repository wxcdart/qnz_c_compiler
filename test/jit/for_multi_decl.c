/* `for (int i = 0, j = 5; ...)`: every declarator in the for-init must be
 * declared (semantic scope) and initialized (lowering). Previously only the
 * first was, so the second was "undeclared" or, when it parsed, garbage. */
#include <stdio.h>
int main(void) {
    int bad = 0;
    int s = 0;
    for (int i = 0, j = 5; i < 3; i++) s += j;
    if (s != 15) { printf("s=%d\n", s); bad++; }
    int t = 0;
    for (int i = 0, j = 1; i < 10; i += j) t += j;
    if (t != 10) { printf("t=%d\n", t); bad++; }
    int u = 0;
    for (int a = 2, b = 3, c = 4; a < 20; a += b) u += c;
    if (u != 24) { printf("u=%d\n", u); bad++; }
    int arr[4] = {1, 2, 3, 4}, w = 0;
    for (int i = 0, *p = arr; i < 4; i++, p++) w += *p;      /* mixed int / pointer */
    if (w != 10) { printf("w=%d\n", w); bad++; }
    int x = 0;
    for (int i = 0, n; i < 6; i += n) { n = 2; x += n; }      /* later declarator uninitialized */
    if (x != 6) { printf("x=%d\n", x); bad++; }
    int y = 0;
    for (int i = 0, j = 10; i < j; i++, j--) y++;             /* both used in cond and step */
    if (y != 5) { printf("y=%d\n", y); bad++; }
    printf(bad ? "FAIL\n" : "OK\n");
    return bad != 0;
}
