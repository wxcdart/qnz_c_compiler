/* Scalar ordered and unordered comparisons in result and branch consumers. */
#include <math.h>
#include <stdio.h>

static volatile int branch;
#define PREDICATES(a, b) (((a) < (b)) | (((a) <= (b)) << 1) | \
    (((a) > (b)) << 2) | (((a) >= (b)) << 3) | \
    (((a) == (b)) << 4) | (((a) != (b)) << 5))

int main(void) {
    volatile double nan = NAN, zero = 0.0, one = 1.0;
    volatile float fnan = NAN, fzero = 0.0f, fone = 1.0f;
    int unordered_left = PREDICATES(nan, zero);
    int unordered_right = PREDICATES(zero, nan);
    int ordered_lt = PREDICATES(zero, one);
    int ordered_eq = PREDICATES(zero, zero);
    int ordered_gt = PREDICATES(one, zero);
    int funordered = PREDICATES(fnan, fzero);
    int fordered = PREDICATES(fone, fzero);
    if (nan < zero) branch |= 1;
    if (zero <= nan) branch |= 2;
    if (nan > zero) branch |= 4;
    if (zero >= nan) branch |= 8;
    if (nan == zero) branch |= 16;
    if (zero != nan) branch |= 32;
    /* An integer compare after the FP cases still uses integer conditions. */
    volatile int negative = -1, izero = 0;
    int signed_lt = PREDICATES(negative, izero);
    int unsigned_gt = PREDICATES((unsigned)negative, (unsigned)izero);
    printf("%d %d %d %d %d %d %d %d\n", unordered_left, unordered_right,
           ordered_lt, ordered_eq, ordered_gt, funordered, fordered, branch);
    return !(unordered_left == 32 && unordered_right == 32 &&
             ordered_lt == 35 && ordered_eq == 26 && ordered_gt == 44 &&
             funordered == 32 && fordered == 44 && branch == 32 &&
             signed_lt == 35 && unsigned_gt == 44);
}
