/* Sprint 1050: AArch64 fixed two-double struct arguments and returns.
 * isa-skip: x86_64 aarch32 riscv64 riscv32
 * Define HFA_PAIR_CALLER or HFA_PAIR_PROVIDER for separate compiler TUs.
 */
#include <stdint.h>
#include <stdio.h>

typedef struct { double x, y; } pair;
int accept_pair(int before, pair value, double marker, int after);
pair make_pair(int selector);
int exhaust_pair(double f0, double f1, double f2, double f3, double f4,
                 double f5, double f6, pair value, double next, int marker);

#ifndef HFA_PAIR_CALLER
__attribute__((noinline)) int accept_pair(int before, pair value, double marker, int after) {
    return (value.x == 3.25) | ((value.y == -7.75) << 1) |
           ((marker == 4.125) << 2) | ((before == 17 && after == 37) << 3);
}
__attribute__((noinline)) pair make_pair(int selector) {
    if (selector == 1) {
        pair local = {3.25, -7.75};
        return local;
    }
    return (pair){-0.0, 5.125};
}
__attribute__((noinline)) int exhaust_pair(double f0, double f1, double f2, double f3,
                                            double f4, double f5, double f6,
                                            pair value, double next, int marker) {
    return (value.x == 3.25) | ((value.y == -7.75) << 1) | ((next == 4.125) << 2) |
           ((marker == 37) << 3) | ((f0 + f1 + f2 + f3 + f4 + f5 + f6 == 28) << 4);
}
#endif

#ifndef HFA_PAIR_PROVIDER
static int (*volatile accept_indirect)(int, pair, double, int) = accept_pair;
static pair (*volatile make_indirect)(int) = make_pair;
/* Force a register comparison so the signed-zero ABI check does not
 * depend on folding a 64-bit constant into an AArch64 CMP immediate. */
static volatile uint64_t negative_zero_bits = UINT64_C(0x8000000000000000);

int main(void) {
    pair value = {3.25, -7.75};
    int arg_direct = accept_pair(17, value, 4.125, 37);
    int arg_indirect = accept_indirect(17, value, 4.125, 37);
    pair first = make_pair(1);
    union { pair value; uint64_t words[2]; } second = {.value = make_indirect(2)};
    int ret_direct = (first.x == 3.25) | ((first.y == -7.75) << 1);
    int ret_indirect = (second.words[0] == negative_zero_bits) |
                       ((second.value.y == 5.125) << 1);
    int fallback = exhaust_pair(1, 2, 3, 4, 5, 6, 7, value, 4.125, 37);
    printf("arg=%d,%d ret=%d,%d fallback=%d\n", arg_direct, arg_indirect,
           ret_direct, ret_indirect, fallback);
    return 0;
}
#endif
