/* Sprint 573: named SysV long-double arguments retain their signaling class.
 * Named/unnamed integer and double controls also check the register save order. */
// flags: -fsignaling-nans
// expect: gc=1,0,0
// expect: zc=1,0,0
#include <stdio.h>
int gc_named(long double, int, double, ...);
int zc_named(long double, int, double, ...);
#define TEST(check) check(s, 17, 2.5, 29, 1.5), check(q, 17, 2.5, 29, 1.5), check(12.5L, 17, 2.5, 29, 1.5)
int main(void) {
    volatile long double s = __builtin_nansl("0x123");
    volatile long double q = __builtin_nanl("0x123");
    printf("gc=%d,%d,%d\n", TEST(gc_named));
    printf("zc=%d,%d,%d\n", TEST(zc_named));
    return 0;
}
