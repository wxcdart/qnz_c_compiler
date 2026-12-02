/* Regression test: the auto-vectorizer must only rewrite a loop as a
 * vector reduction when the accumulator is a plain sum (or product,
 * min/max, etc.) fed by a load.  A Horner-style recurrence such as
 * s = s*31 + a[i] is NOT a reduction: the accumulator operand of the
 * add is a multiply, not a plain load/mov.  The vectorizer used to
 * misdetect it and produce a wrong result at -O3.
 */
#include <stdio.h>

static int a[64];

int main(void) {
    for (int i = 0; i < 64; i++) a[i] = i % 7;

    /* Bug case: multiply-accumulate recurrence (Horner form). */
    unsigned long long s = 0;
    for (int i = 0; i < 64; i++) s = s * 31 + (unsigned)a[i];

    /* Same shape with a different multiplier and int accumulator. */
    unsigned u = 1;
    for (int i = 0; i < 64; i++) u = u * 7 + (unsigned)a[i];

    /* Control: plain sum reduction, which must still vectorize
     * correctly. */
    long t = 0;
    for (int i = 0; i < 64; i++) t += a[i];

    /* Control: offset sum starting from a non-zero pre-loop value. */
    int v = 5;
    for (int i = 0; i < 64; i++) v = v + a[i];

    printf("%llu %u %ld %d\n", s, u, t, v);
    return 0;
}
