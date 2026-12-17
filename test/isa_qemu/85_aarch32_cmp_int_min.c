/* Sprint 651: replacing CMP #INT_MIN with CMN #0x80000000 changes
 * signed overflow flags on ARM. Keep constant-argument clone and
 * signed branch coverage, with safe input values that show the error. */
#include <limits.h>
#include <stdio.h>

static volatile int values[] = {INT_MIN, INT_MIN + 1, -1, 0, 1, INT_MAX};

__attribute__((noinline)) static int ge(int x, int bound) {
    return x >= bound;
}

__attribute__((noinline)) static int less(int x, int bound) {
    return x < bound;
}

__attribute__((noinline)) static int clipped_loop(int index, int bound) {
    int entered = 0;
    for (; index < bound; ++index) {
        entered = 1;
        break;
    }
    return entered;
}

int main(void) {
    int ok = 1;
    for (int i = 0; i < 6; ++i) {
        const int x = values[i];
        if (ge(x, INT_MIN) != 1 || less(x, INT_MIN) != 0 ||
            clipped_loop(x, INT_MIN) != 0) ok = 0;
        if (ge(x, -1) != (i >= 2) || less(x, -1) != (i < 2) ||
            clipped_loop(x, -1) != (i < 2)) ok = 0;
    }
    printf("ok=%d\n", ok);
    return !ok;
}
