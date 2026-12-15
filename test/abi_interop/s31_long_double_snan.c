/* Sprint 573/588: SysV long-double signaling NaNs retain their class
 * through named and unnamed arguments and scalar/complex/struct returns.
 * Integer and double controls also check the register save order. */
// flags: -fsignaling-nans
// expect: gc=1,0,0 unnamed=4 ret=1,0,1 cx=3,0 struct=1
// expect: zc=1,0,0 unnamed=4 ret=1,0,1 cx=3,0 struct=1
#include <stdio.h>
struct one_ld { long double x; };
int gc_named(long double, int, double, ...);
int zc_named(long double, int, double, ...);
int gc_unnamed(int, ...);
int zc_unnamed(int, ...);
long double gc_ret(long double);
long double zc_ret(long double);
_Complex long double gc_ret_cx(_Complex long double);
_Complex long double zc_ret_cx(_Complex long double);
struct one_ld gc_ret_struct(struct one_ld);
struct one_ld zc_ret_struct(struct one_ld);
#define NAMED(check) check(s, 17, 2.5, 29, 1.5), check(q, 17, 2.5, 29, 1.5), check(12.5L, 17, 2.5, 29, 1.5)
#define RET(check) __builtin_issignaling(check(s)), __builtin_issignaling(check(q)), __builtin_issignaling(check(neg_s))
int main(void) {
    volatile long double s = __builtin_nansl("0x123");
    volatile long double q = __builtin_nanl("0x123");
    volatile long double neg_s = -__builtin_nansl("0x456");
    volatile _Complex long double cx, cq;
    __real__ cx = s;
    __imag__ cx = neg_s;
    __real__ cq = q;
    __imag__ cq = q;
    struct one_ld st = {s};
    printf("gc=%d,%d,%d unnamed=%d ret=%d,%d,%d cx=%d,%d struct=%d\n",
           NAMED(gc_named), gc_unnamed(3, s, q, 12.5L), RET(gc_ret),
           __builtin_issignaling(__real__ gc_ret_cx(cx)) +
               2 * __builtin_issignaling(__imag__ gc_ret_cx(cx)),
           __builtin_issignaling(__real__ gc_ret_cx(cq)) +
               2 * __builtin_issignaling(__imag__ gc_ret_cx(cq)),
           __builtin_issignaling(gc_ret_struct(st).x));
    printf("zc=%d,%d,%d unnamed=%d ret=%d,%d,%d cx=%d,%d struct=%d\n",
           NAMED(zc_named), zc_unnamed(3, s, q, 12.5L), RET(zc_ret),
           __builtin_issignaling(__real__ zc_ret_cx(cx)) +
               2 * __builtin_issignaling(__imag__ zc_ret_cx(cx)),
           __builtin_issignaling(__real__ zc_ret_cx(cq)) +
               2 * __builtin_issignaling(__imag__ zc_ret_cx(cq)),
           __builtin_issignaling(zc_ret_struct(st).x));
    return 0;
}
