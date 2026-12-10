/* isa-skip: aarch32 riscv32
 * Mixed scalar/complex integer arithmetic must use the common element
 * width, independently of the return type, and a return must convert
 * narrower complex operands one component at a time. */
#include <stdio.h>

static __attribute__((noinline)) _Complex long long mk(void) {
    return 10000000000LL + 7i;
}

static __attribute__((noinline)) _Complex long long widen(int n) {
    _Complex int v = n - 11i;
    return v;
}

static __attribute__((noinline)) _Complex long long widen_expr(int n) {
    return n - 13i;
}

int main(void) {
    _Complex long long z = mk();
    printf("%lld %lld\n", (long long)__real__ z, (long long)__imag__ z);
    z = mk();
    printf("%lld %lld\n", (long long)__real__ z, (long long)__imag__ z);
    z = widen(-9);
    printf("%lld %lld\n", (long long)__real__ z, (long long)__imag__ z);
    z = widen_expr(-17);
    printf("%lld %lld\n", (long long)__real__ z, (long long)__imag__ z);
    printf("%lld %lld\n", (long long)__real__(10000000000LL + 7i),
           (long long)__real__(7i + 10000000000LL));
    return 0;
}
