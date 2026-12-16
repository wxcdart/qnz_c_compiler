#include "cases.h"

/* Pin a sentinel in r9 across each call. A global register variable makes
 * GCC keep the value in r9 itself, so any callee that clobbers r9 without
 * restoring it is caught deterministically - no reliance on how the
 * allocator happens to spill six locals. */
#if defined(__GNUC__) || defined(__clang__)
register unsigned r9val __asm__("r9");
#define HAVE_R9_PIN 1
#endif

static int check(unsigned got, unsigned want) {
    return got == want ? 0 : 1;
}

int main(void) {
    int fails = 0;
#if HAVE_R9_PIN
    r9val = 0x1A2B3C4Du;
    fails += check(var5(1, 2, 3, 4, 5, 6, 7), 28u);
    fails += check(r9val, 0x1A2B3C4Du);

    r9val = 0x0BADF00Du;
    fails += check(short_disp(100u), 201u);
    fails += check(r9val, 0x0BADF00Du);
#else
    /* Fallback for compilers without global register variables: six values
     * live across the call, summed immediately after. */
    int v1 = 11, v2 = 22, v3 = 33, v4 = 44, v5 = 55, v6 = 66;
    unsigned r = var5(1, 2, 3, 4, 5, 6, 7);
    fails += check(r, 28u);
    fails += check((unsigned)(v1 + v2 + v3 + v4 + v5 + v6), 231u);
#endif
    return fails;
}
