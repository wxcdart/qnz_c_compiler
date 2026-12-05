/* Regression (Sprint 301): a ternary with a 64-bit integer arm and a float
 * arm must convert the integer arm to float with a single rounding
 * (C99 6.5.15 usual arithmetic conversions make the result type float).
 * The semantic visitor stamped the ternary node with the then-arm's type,
 * so on the return and assignment paths lowering treated the expression
 * as long, converted int64 -> double with a bare cvtsi2sd, and the later
 * double -> float narrowing double-rounded.  Decl-init and the else-arm
 * forms were already correct (decl_eval_node re-stamps via the expr.c
 * ternary handler; the else-arm form's then-arm is the float arm).
 *
 * s = 2^62 + 2^38 + 2^9 is the discriminating value: as a double it first
 * rounds to 2^62 + 2^38 (tie to even at the dropped bit), which then ties
 * to 2^62 as a float (0x5e800000); converted directly to float the extra
 * 2^9 breaks the tie upward, giving 2^62 + 2^39 (0x5e800001). */
#include <string.h>
#include <stdint.h>

static uint32_t bits(float v) { uint32_t u; memcpy(&u, &v, 4); return u; }

__attribute__((noinline)) static float ret_then(long s, int c) { return c ? s : 1.0f; }
__attribute__((noinline)) static float ret_else(long s, int c) { return c ? 1.0f : s; }
__attribute__((noinline)) static float assign_then(long s, int c) {
    float x = 0.0f;
    x = c ? s : 1.0f;
    return x;
}
__attribute__((noinline)) static float declinit_then(long s, int c) {
    float x = c ? s : 1.0f;
    return x;
}
__attribute__((noinline)) static float sink(float v) { return v; }
__attribute__((noinline)) static float arg_then(long s, int c) {
    return sink(c ? s : 1.0f);
}

int main(void) {
    volatile long s = (long)(((unsigned long)1 << 62) + ((unsigned long)1 << 38) +
                             ((unsigned long)1 << 9));
    volatile int one = 1, zero = 0;
    if (bits(ret_then(s, one)) != 0x5e800001u) return 1;
    if (bits(ret_then(s, zero)) != 0x3f800000u) return 2;
    if (bits(ret_else(s, zero)) != 0x5e800001u) return 3;
    if (bits(ret_else(s, one)) != 0x3f800000u) return 4;
    if (bits(assign_then(s, one)) != 0x5e800001u) return 5;
    if (bits(declinit_then(s, one)) != 0x5e800001u) return 6;
    if (bits(arg_then(s, one)) != 0x5e800001u) return 7;
    return 0;
}
