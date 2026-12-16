#ifndef A32_FP16_VARIADIC_CASES_H
#define A32_FP16_VARIADIC_CASES_H

#include <stdint.h>

/* AArch32 AAPCS base PCS: in a variadic call every argument, _Float16
 * included, travels in the core register/stack word stream, and a
 * variadic function's _Float16 result returns in r0 (not s0). */
_Float16 var_ret(int which, ...);
uint32_t anon_args(int tag, ...);
uint32_t named_half(_Float16 a, int tag, ...);
uint32_t stack_halves(int a, int b, int c, int d, ...);

#endif
