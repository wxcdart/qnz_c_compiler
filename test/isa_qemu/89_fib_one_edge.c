/* Sprint 662: a provable two-self-call sum can loop one edge. Near
 * matches keep both calls. Test the full signed base range boundaries. */
#include <limits.h>
#include <stdio.h>

__attribute__((noinline)) long long loop_fib(int n) {
    return n < 2 ? n : loop_fib(n - 1) + loop_fib(n - 2);
}

__attribute__((noinline)) long long other_stride(int n) {
    return n < 3 ? n : other_stride(n - 1) + other_stride(n - 3);
}

__attribute__((noinline, weak)) long long weak_fib(int n) {
    return n < 2 ? n : weak_fib(n - 1) + weak_fib(n - 2);
}

static volatile int inputs[] = {INT_MIN, -9, 0, 1, 2, 7, 15, 21};

int main(void) {
    const long long expected[] = {INT_MIN, -9, 0, 1, 1, 13, 610, 10946};
    for (int j = 0; j < 8; ++j) {
        int n = inputs[j];
        if (loop_fib(n) != expected[j] || weak_fib(n) != expected[j]) return 1;
    }
    if (other_stride(inputs[5]) != 10) return 2;
    puts("fib edge loop ok");
    return 0;
}
