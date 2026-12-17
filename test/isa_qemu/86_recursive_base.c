/* Sprint 654: signed base-case return, both recursive calls, and a store
 * before the guard that must not be skipped. */
#include <limits.h>
#include <stdio.h>

__attribute__((noinline)) long recur(int n) {
    return n < 2 ? n : recur(n - 1) + recur(n - 2);
}

__attribute__((noinline)) long recur_wide(int n) {
    return n < 1000 ? n : recur_wide(n - 1) + recur_wide(n - 2);
}

static volatile int observed;

__attribute__((noinline)) long recur_effect(int n) {
    observed = n;
    return n < 2 ? n : recur_effect(n - 1) + recur_effect(n - 2);
}

int main(void) {
    volatile int low = INT_MIN, neg = -3, zero = 0, one = 1, high = 14, wide = 1001;
    if (recur(low) != INT_MIN || recur(neg) != -3 || recur(zero) != 0 || recur(one) != 1 ||
        recur(high) != 377 || recur_wide(low) != INT_MIN || recur_wide(wide) != 2996 ||
        recur_effect(neg) != -3 || observed != -3)
        return 1;
    puts("recursive base ok");
    return 0;
}
