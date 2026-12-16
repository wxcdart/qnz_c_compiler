#include "cases.h"

/* Each probe materializes its arguments immediately before the call and
 * consumes the result at once: no value has to survive a call in a
 * callee-saved register (ZeroCC's AArch32 backend currently clobbers r9,
 * which is callee-saved under the AAPCS - a separate, pre-existing bug). */
static __attribute__((noinline)) uint32_t t_ret(void) {
    uint16_t b;
    _Float16 h = var_ret(1);
    __builtin_memcpy(&b, &h, sizeof b);
    if (b != 0x4080) return 1;
    h = var_ret(0);
    __builtin_memcpy(&b, &h, sizeof b);
    if (b != 0xc300) return 2;
    return 0;
}
static __attribute__((noinline)) uint32_t t_anon(void) {
    volatile double x = 2.25;
    uint32_t r = anon_args(17, (_Float16)x, 19, 8.25, (_Float16)-3.5, -37);
    return r ? 10 + r : 0;
}
static __attribute__((noinline)) uint32_t t_named(void) {
    volatile double x = 2.25;
    uint32_t r = named_half((_Float16)x, 21, (_Float16)-3.5, 15);
    return r ? 20 + r : 0;
}
static __attribute__((noinline)) uint32_t t_stack(void) {
    volatile double x = 2.25;
    uint32_t r = stack_halves(1, 2, 3, 4, (_Float16)x, (_Float16)-3.5, 9);
    return r ? 30 + r : 0;
}

int main(void) {
    uint32_t r;
    if ((r = t_ret())) return (int)r;
    if ((r = t_anon())) return (int)r;
    if ((r = t_named())) return (int)r;
    if ((r = t_stack())) return (int)r;
    return 0;
}
