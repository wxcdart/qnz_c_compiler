/* Sprint 1503: unpacking a _Float16 parameter must not clobber the integer
 * arguments that are still in their registers (AArch32 VFP convention). */
#include <stdio.h>

__attribute__((noinline)) static int mixed(_Float16 a, long z, double y, _Float16 b, int w) {
    return (int)(float)a * 100000 + (int)z * 1000 + (int)(y * 2) * 100 + (int)(float)b * 10 + w;
}

__attribute__((noinline)) static int check(_Float16 v, int s, int t) {
    return (int)(float)v * 100 + s * 10 + t;
}

int main(void) {
    volatile int one = 1;
    printf("%d %d\n", mixed(one, 7, 2.5, one + 3, 9), check(one + 39, 2, 3));
    return 0;
}
