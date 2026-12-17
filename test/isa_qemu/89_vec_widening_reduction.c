/* Sprint 657 probe fix: widening integer reduction. A 64-bit accumulator
 * over 32-bit elements must not accumulate in 32-bit vector lanes: the
 * lane sums and horizontal total wrap mod 2^32 while the scalar loop
 * keeps the full 64-bit sum, so totals outside int32 came back off by a
 * multiple of 2^32 at -O2/-O3. The vectorizer now refuses widening
 * integer reductions; these sums (all outside int32) must match the
 * scalar model on every target. long long is 64-bit on ILP32 too. */
#include <stdio.h>
#include <limits.h>

static int ia[257];
static unsigned ua[100];

__attribute__((noinline)) static long long sum_ll_fixed(const int *p) {
    long long s = 0;
    for (int i = 0; i < 100; i++) s += p[i];
    return s;
}
__attribute__((noinline)) static long long sum_ll_rt(const int *p, int n) {
    long long s = 5;
    for (int i = 0; i < n; i++) s += p[i];
    return s;
}
__attribute__((noinline)) static unsigned long long sum_ull(const unsigned *p) {
    unsigned long long s = 0;
    for (int i = 0; i < 100; i++) s += p[i];
    return s;
}
__attribute__((noinline)) static long long sum_ll_u(const unsigned *p) {
    long long s = 0;
    for (int i = 0; i < 100; i++) s += p[i];
    return s;
}
__attribute__((noinline)) static unsigned long long sum_ull_s(const int *p) {
    unsigned long long s = 0;
    for (int i = 0; i < 100; i++) s += p[i];
    return s;
}

int main(void) {
    for (int i = 0; i < 257; i++) ia[i] = -1000003 - i * 7919;
    ia[3] = INT_MIN;
    ia[100] = INT_MAX;
    for (int i = 0; i < 100; i++) ua[i] = 4000000000u;
    printf("%lld %lld %lld %llu %lld %llu\n",
           sum_ll_fixed(ia), sum_ll_rt(ia, 63), sum_ll_rt(ia, 65),
           sum_ull(ua), sum_ll_u(ua), sum_ull_s(ia));
    return 0;
}
