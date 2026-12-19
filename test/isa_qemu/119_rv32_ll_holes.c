/* Sprint 764: riscv32 named long long placement. A named 64-bit
 * argument packs into the next two a-registers with no even-pair
 * rule (int,ll -> a0,a1:a2) and splits between a7 and the stack;
 * only anonymous variadic arguments take the even-pair rule. The
 * caller, callee save and va_start accounting applied the AAPCS32
 * rule to riscv32, so zerocc agreed with itself but not with GCC
 * (ll_holes arg2 wrong in both interop directions). */
#include <stdio.h>
#include <stdarg.h>

__attribute__((noinline)) static int ll_holes(int p0, long long p1, double p2,
        int p3, float p4, long long p5, double p6, ...) {
    if (p0 != 1001) return 1;
    if (p1 != 0x1122334455660002LL) return 2;
    if (p2 != 3.25) return 3;
    if (p3 != 1004) return 4;
    if (p4 != 5.25f) return 5;
    if (p5 != 0x1122334455660006LL) return 6;
    if (p6 != 7.25) return 7;
    va_list ap;
    va_start(ap, p6);
    long long t = va_arg(ap, long long);
    double d = va_arg(ap, double);
    int i = va_arg(ap, int);
    va_end(ap);
    if (t != 0x2233445566770258LL) return 100;
    if (d != 601.25) return 101;
    if (i != 3602) return 102;
    return 0;
}
__attribute__((noinline)) static int fx_odd(int a, long long b, int c) {
    return !(a == 1 && b == 0x1122334455667788LL && c == 3);
}
__attribute__((noinline)) static int fx_split(int a, int b, int c, int d,
        int e, int f, int g, long long h, int i) {
    return !(a + b + c + d + e + f + g == 28 &&
             h == 0x1122334455667788LL && i == 9);
}
__attribute__((noinline)) static int fx_stack(int a, int b, int c, int d,
        int e, int f, int g, int h, int i, long long j, int k) {
    return !(a + b + c + d + e + f + g + h == 36 && i == 9 &&
             j == 0x1122334455667788LL && k == 11);
}
__attribute__((noinline)) static int va_tail(int a, ...) {
    va_list ap;
    va_start(ap, a);
    long long t = va_arg(ap, long long);
    double d = va_arg(ap, double);
    int i = va_arg(ap, int);
    va_end(ap);
    return !(a == 1 && t == 0x1122334455667788LL && d == 2.5 && i == 7);
}

int main(void) {
    int r = ll_holes(1001, 0x1122334455660002LL, 3.25, 1004, 5.25f,
                     0x1122334455660006LL, 7.25,
                     0x2233445566770258LL, 601.25, 3602);
    int (*volatile fp)(int, long long, double, int, float, long long,
                       double, ...) = ll_holes;
    int r2 = fp(1001, 0x1122334455660002LL, 3.25, 1004, 5.25f,
                0x1122334455660006LL, 7.25,
                0x2233445566770258LL, 601.25, 3602);
    printf("%d %d %d %d %d %d\n", r, r2,
           fx_odd(1, 0x1122334455667788LL, 3),
           fx_split(1, 2, 3, 4, 5, 6, 7, 0x1122334455667788LL, 9),
           fx_stack(1, 2, 3, 4, 5, 6, 7, 8, 9, 0x1122334455667788LL, 11),
           va_tail(1, 0x1122334455667788LL, 2.5, 7));
    return 0;
}
