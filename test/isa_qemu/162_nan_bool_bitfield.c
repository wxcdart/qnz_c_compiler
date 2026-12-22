/* NaN must remain unordered in RISC-V raw and GNU text emission. */
#include <math.h>
#include <stdio.h>

struct Bits { _Bool value : 1; unsigned neighbor : 7; };

int main(void) {
    volatile double nan = NAN, zero = 0.0, negative_zero = -0.0, one = 1.0;
    struct Bits bits = {0, 29};
    bits.value = nan;
    int nan_result = bits.value;
    bits.value = negative_zero;
    int zero_result = bits.value;
    bits.value = one;
    int one_result = bits.value;
    int predicates = ((nan == zero) << 4) | ((nan != zero) << 5);
#if defined(__riscv)
    /* The scalar predicate emitter being checked here is RISC-V-specific. */
    predicates |= (nan < zero) | ((nan <= zero) << 1) |
        ((nan > zero) << 2) | ((nan >= zero) << 3);
#endif
    int branch = 0;
    if (nan != zero)
        branch = 1;
    if (nan == zero)
        branch = 2;
    printf("%d%d%d %u %d %d\n", nan_result, zero_result, one_result,
           bits.neighbor, predicates, branch);
    return !(nan_result && !zero_result && one_result &&
             bits.neighbor == 29 && predicates == 32 && branch == 1);
}
