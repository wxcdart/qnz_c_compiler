#include <stdio.h>

/* Sprint 778 (Lua TAILCALL operands zeroed at -O2): peephole
 * double-NOT cancellation rewrote ~(~x) to a copy of the inner NOT's
 * source temp without checking that temp still held x. With temp
 * reuse (NOT r17,r16; MOV_REG r16,r17 from shift-by-0; NOT r17,r17
 * after copy_prop) the copy read the redefined temp and produced ~x. */
static unsigned int not_shift_not(unsigned int x) { return ~((~x) << 0); }
static unsigned int not_shr_not(unsigned int x) { return ~((~x) >> 0); }
static int neg_shift_neg(int x) { return -((-x) << 0); }
static unsigned int double_not(unsigned int x) { return ~~x; }

int main(void) {
    unsigned int x = 127;
    if (not_shift_not(x) != x || not_shr_not(x) != x ||
        neg_shift_neg(127) != 127 || double_not(x) != x) {
        fprintf(stderr, "FAIL: %u %u %d %u\n", not_shift_not(x),
                not_shr_not(x), neg_shift_neg(127), double_not(x));
        return 1;
    }
    printf("PASS: peephole_double_not_redefined_src\n");
    return 0;
}
