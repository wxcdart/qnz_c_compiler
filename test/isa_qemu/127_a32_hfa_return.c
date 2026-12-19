/* Sprint 830: AArch32 HFA return interop. A non-variadic function
 * returning a homogeneous float/double aggregate of 1-4 leaves
 * (nested included) returns it in s0-s3 / d0-d3, not through an
 * sret pointer; zerocc previously used sret for every HFA return
 * over 4 bytes, agreeing with itself while GCC interop failed in
 * both directions. A variadic function keeps the base AAPCS sret
 * return. Half-precision HFA returns are excluded: GCC returns
 * only the last member in s0, which is self-inconsistent. */
#include <stdarg.h>
#include <stdio.h>

typedef struct { float a; } F1;
typedef struct { float a, b, c, d; } F4;
typedef struct { double a; } D1;
typedef struct { double a, b, c, d; } D4;
typedef struct { F4 inner; int tag; } Wrap;

__attribute__((noinline)) static F1 ret_f1(float x) {
    F1 v = {x};
    return v;
}
__attribute__((noinline)) static F4 ret_f4(float x) {
    F4 v = {x, x + 1, x + 2, x + 3};
    return v;
}
__attribute__((noinline)) static D1 ret_d1(double x) {
    D1 v = {x};
    return v;
}
__attribute__((noinline)) static D4 ret_d4(double x) {
    D4 v = {x, x + 1, x + 2, x + 3};
    return v;
}
__attribute__((noinline)) static F4 ret_member(Wrap w) { return w.inner; }
__attribute__((noinline)) static F4 ret_var(int n, ...) {
    va_list ap;
    va_start(ap, n);
    double x = va_arg(ap, double);
    va_end(ap);
    F4 v = {(float)x, (float)x + 1, (float)x + 2, (float)x + 3};
    return v;
}

int main(void) {
    int fails = 0;
    fails += !(ret_f1(1.25f).a == 1.25f);
    F4 f = ret_f4(1.25f);
    fails += !(f.a == 1.25f && f.b == 2.25f && f.c == 3.25f && f.d == 4.25f);
    fails += !(ret_d1(1.25).a == 1.25);
    D4 d = ret_d4(1.25);
    fails += !(d.a == 1.25 && d.b == 2.25 && d.c == 3.25 && d.d == 4.25);
    Wrap w = {{1.25f, 2.25f, 3.25f, 4.25f}, 3};
    fails += !(ret_member(w).b == 2.25f);
    F4 (*volatile fp)(float) = ret_f4;
    fails += !(fp(1.25f).c == 3.25f);
    fails += !(ret_var(1, 1.25).d == 4.25f);
    printf("fails=%d\n", fails);
    return fails;
}
