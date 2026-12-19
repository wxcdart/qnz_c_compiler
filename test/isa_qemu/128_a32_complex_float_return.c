/* Sprint 834: AArch32 _Complex float return lane interop. A fixed
 * prototype returns _Complex float in s0/s1 (lanes 0/1 of d0);
 * zerocc previously used s0/s2 in both caller and callee, agreeing
 * with itself while GCC interop failed in both directions. A
 * variadic AArch32 floating _Complex return is sret (base PCS),
 * like the Sprint 830 variadic HFA return. Scalar-operand complex
 * returns build the {real, 0} object instead of writing model
 * doubles into the return registers.
 * isa-skip: x86_64 aarch64 riscv64 riscv32 (AArch32 ABI shape;
 * scalar-operand complex return is a pre-existing gap there) */
#include <stdarg.h>
#include <stdio.h>

__attribute__((noinline)) static _Complex float cf(float x) {
    _Complex float v;
    __real__ v = x;
    __imag__ v = x + 1;
    return v;
}
__attribute__((noinline)) static _Complex double cd(double x) {
    _Complex double v;
    __real__ v = x;
    __imag__ v = x + 1;
    return v;
}
__attribute__((noinline)) static _Complex float cf_var(int n, ...) {
    va_list ap;
    va_start(ap, n);
    double x = va_arg(ap, double);
    va_end(ap);
    _Complex float v;
    __real__ v = (float)x;
    __imag__ v = (float)x + 1;
    return v;
}
__attribute__((noinline)) static _Complex double cd_var(int n, ...) {
    va_list ap;
    va_start(ap, n);
    double x = va_arg(ap, double);
    va_end(ap);
    _Complex double v;
    __real__ v = x;
    __imag__ v = x + 1;
    return v;
}
__attribute__((noinline)) static _Complex float cf_scalar(float x) {
    return x;
}
__attribute__((noinline)) static _Complex float cf_int(int x) {
    return x;
}
__attribute__((noinline)) static _Complex double cd_scalar(double x) {
    return x;
}
__attribute__((noinline)) static _Complex float cf_arg(_Complex float z) {
    return z;
}

int main(void) {
    int fails = 0;
    _Complex float a = cf(1.25f);
    fails += !(__real__ a == 1.25f && __imag__ a == 2.25f);
    _Complex double b = cd(1.25);
    fails += !(__real__ b == 1.25 && __imag__ b == 2.25);
    _Complex float c = cf_var(1, 1.25);
    fails += !(__real__ c == 1.25f && __imag__ c == 2.25f);
    _Complex double d = cd_var(1, 1.25);
    fails += !(__real__ d == 1.25 && __imag__ d == 2.25);
    _Complex float e = cf_scalar(1.25f);
    fails += !(__real__ e == 1.25f && __imag__ e == 0.0f);
    _Complex float f = cf_int(3);
    fails += !(__real__ f == 3.0f && __imag__ f == 0.0f);
    _Complex double g = cd_scalar(1.25);
    fails += !(__real__ g == 1.25 && __imag__ g == 0.0);
    _Complex float h = cf_arg(a);
    fails += !(__real__ h == 1.25f && __imag__ h == 2.25f);
    printf("fails=%d\n", fails);
    return fails;
}
