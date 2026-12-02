#include <stdio.h>
#include <assert.h>

/* Regression: sanitizer prologue calls (__asan_init, __asan_poison_*) are
 * OP_CALLs emitted outside the main call-lowering path. Without their own
 * per-call side-table entries they shifted the running OP_CALL ordinal, so
 * under -fsanitize=address every later call in the function read the wrong
 * float-argument stack slots. */

static double add9(double a, double b, double c, double d, double e,
                   double f, double g, double h, double i) {
    return a + b + c + d + e + f + g + h + i;
}

int main(void) {
    double r = add9(1, 2, 3, 4, 5, 6, 7, 8, 9);
    assert(r == 45.0);
    printf("asan_float_args passed\n");
    return 0;
}
