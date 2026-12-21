/* Sprint 964 (parked 759): an int shift whose count is long long is a
 * 32-bit op -- the result type is the promoted left operand. Pair-
 * lowering it on ILP32 returned a GPR64 temp, and the int->double
 * conversion in an FP comparison read only the low word, leaving the
 * high-word dest unallocated (AArch32 raw segfault, text `mov ??, r1`).
 * ILP32 fuzz seed 1, expr case 164. */
#include <stdio.h>

__attribute__((noinline)) int check(int a, long long s) {
    int r = 0;
    r += ((-775.0 < (a << (s & 15))) ? 1 : 0);
    r += ((-2000.0 < (a << (s & 15))) ? 2 : 0);
    r += (((a >> (s & 3)) > -2.0) ? 4 : 0);
    r += ((((unsigned)a >> (s & 3)) > 100.0f) ? 8 : 0);
    r += (((signed char)a << (s & 15)) == -1024 ? 16 : 0);
    r += (((unsigned short)3 << (s & 15)) > 1000.0 ? 32 : 0);
    return r;
}

int main(void) {
    volatile int a = -1;
    volatile long long s = 10;
    int r = check(a, s);
    printf("%d\n", r);
    return r == 62 ? 0 : 1;
}
