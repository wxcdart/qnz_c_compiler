#include <stdio.h>
#include <stdlib.h>
#include <assert.h>

/* Regression: the per-call side tables (call_fp_spills & co) are indexed at
 * emission by the running OP_CALL ordinal. Passes that NOP out calls
 * (opt_escape malloc promotion / dead malloc, opt_sccp unreachable-block
 * pruning) used to leave their entries behind, shifting every later call's
 * index so it read another call's float-argument stack slots. */

static double add9(double a, double b, double c, double d, double e,
                   double f, double g, double h, double i) {
    return a + b + c + d + e + f + g + h + i;
}

int g_hit = 0;
static void side(void) { g_hit = 42; }

int main(void) {
    /* opt_escape: promotable malloc + matching free NOP'd out */
    int *p = (int *)malloc(16);
    p[0] = 5;
    double r1 = add9(1, 2, 3, 4, 5, 6, 7, 8, 9);
    assert(r1 == 45.0);
    assert(p[0] == 5);
    free(p);

    /* opt_escape: dead allocation (return value unused) NOP'd out */
#ifdef __SANITIZE_ADDRESS__
    /* Host-gcc ASan builds do not run opt_escape; free it so the intended
     * dead allocation is not reported as a leak. */
    free(malloc(8));
#else
    (void)malloc(8);
#endif
    double r2 = add9(9, 8, 7, 6, 5, 4, 3, 2, 1);
    assert(r2 == 45.0);

    /* opt_sccp: constant-false branch prunes a block containing a call */
    if (sizeof(int) == 9999) { side(); }
    double r3 = add9(1, 1, 1, 1, 1, 1, 1, 1, 1);
    assert(r3 == 9.0);
    assert(g_hit == 0);

    printf("escape_side_table passed\n");
    return 0;
}
