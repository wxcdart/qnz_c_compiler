/* Sprint 1623: the compare-and-swap loop behind `op=` extended the old value
 * in place, then compared the CAS result with the changed copy. A successful
 * swap looked like a failure: negative narrow objects had the operation applied
 * repeatedly on every target, and riscv64 could loop forever. */
#include <stdio.h>

_Atomic unsigned au;
_Atomic int ai;
_Atomic short as;
_Atomic signed char ac;
struct { _Atomic unsigned short lo, hi; } _Alignas(4) half;

int main(void) {
    au = 4000000000u; au *= 1; printf("%u\n", (unsigned)au);
    au = 0x80000001u; au *= 1; printf("%u\n", (unsigned)au);
    au = 0xFFFFFFF0u; unsigned r = (au /= 2); printf("%u %u\n", r, (unsigned)au);
    au = 0x90000000u; au >>= 4; printf("%u\n", (unsigned)au);
    au = 0x90000000u; au *= 3; printf("%u\n", (unsigned)au);
    ai = -5; ai *= 3; printf("%d\n", (int)ai);
    ai = -100; ai /= 7; printf("%d\n", (int)ai);
    ai = -64; ai >>= 2; printf("%d\n", (int)ai);
    as = -5; as *= 3; printf("%d\n", (int)as);
    ac = -5; ac *= 3; printf("%d\n", (int)ac);
    as = -100; as /= 7; printf("%d\n", (int)as);
    half.hi = 0x8001; half.hi *= 3; half.lo = 3; half.lo *= 3;
    printf("%u %u\n", (unsigned)half.lo, (unsigned)half.hi);
    return 0;
}
