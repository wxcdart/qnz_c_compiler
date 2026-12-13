/* Sprint 529: join-use audit shapes for the reaching-use consumers
 * (promote_locals forwarding deletion, compare-branch fusion,
 * immediate fold). A join use observes a different definition on
 * another path (ternary/&&/||/switch/goto arms); no consumer may
 * delete, fuse, or fold as if the single reaching definition were
 * the only one. gcc oracle: s=42386 x=14 y=30. */
#include <stdio.h>

volatile int v = 3;
volatile int vc = 1;

int main(void)
{
    int x = 10; x += v;          /* 13, promoted */
    int y = 10; y *= v;          /* 30, promoted */
    int r = 0, s = 0;
    r = vc ? x : 7; s += r;                    /* 13 */
    r = !vc ? x : 7; s += r;                   /* 7 */
    r = !vc ? x : (vc ? y : 1); s += r;        /* 30 */
    if (vc) r = x + 1; else r = 2; s += r;     /* 14 */
    if (!vc) r = x + 1; else r = 2; s += r;    /* 2 */
    s += (x == 13 && y == 30) ? 100 : 1;       /* 100 */
    s += (x == 12 || y == 30) ? 1000 : 1;      /* 1000 */
    s += (vc && x == 13) ? 10000 : 1;          /* 10000 */
    s += (!vc && x == 13) ? 10000 : 1;         /* 1 */
    switch (vc) { case 1: r = x; break; default: r = 5; break; }
    s += r;                                     /* 13 */
    switch (vc + 1) { case 1: r = x; break; default: r = 5; break; }
    s += r;                                     /* 5 */
    if (vc) { r = x; goto L1; } r = 7; L1: s += r;   /* 13 */
    if (!vc) { r = x; goto L2; } r = 7; L2: s += r;  /* 7 */
    int acc = 0;
    for (int i = 0; i < 4; i++) { acc += x; x += 1; }
    s += acc;                                   /* 58, x = 17 */
    int n = 0; while (x > 14) { x--; n++; }     /* n = 3, x = 14 */
    s += n * 10000;                             /* 30000 */
    int b = vc ? (x < y) : (x > y);
    if (b) s += 111; else s += 222;             /* 111 */
    int b2 = (x < y);
    if (b2) s += 11; s += b2;                   /* 12: boolean reused */
    if (x < y && x > 10) s += 1000;             /* 1000 */
    printf("s=%d x=%d y=%d\n", s, x, y);
    return (s == 42386 && x == 14 && y == 30) ? 0 : 1;
}
