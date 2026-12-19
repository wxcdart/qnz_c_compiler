#include <limits.h>
#include <stdio.h>

static volatile int calls;

static long long slow(int x) {
    /* A local keeps this real call out of the inliner. */
    long long result = (long long)x * 2 + 11;
    ++calls;
    return result;
}

long long guarded_zero(int x) {
    if (x < 0) return 0;
    return slow(x) + 2;
}

long long guarded_immediate(int x) {
    if (x < 0) return 4294967295LL;
    return slow(x) + 2;
}

long long guarded_effect(int x) {
    ++calls;
    if (x < 0) return 0;
    return slow(x) + 2;
}

long long guarded_wide(int x) {
    if (x < 0) return 4294967296LL;
    return slow(x) + 2;
}

long long guarded_other_bound(int x) {
    if (x < 1) return 0;
    return slow(x) + 2;
}

int main(void) {
    if (guarded_zero(INT_MIN) != 0 || guarded_zero(-1) != 0 ||
        guarded_immediate(-1) != 4294967295LL || guarded_wide(-1) != 4294967296LL ||
        guarded_other_bound(0) != 0 || calls != 0) return 1;
    if (guarded_zero(0) != 13 || guarded_immediate(INT_MAX) != 4294967307LL ||
        calls != 2) return 2;
    if (guarded_effect(-1) != 0 || calls != 3) return 3;
    if (guarded_effect(1) != 15 || guarded_wide(2) != 17 ||
        guarded_other_bound(1) != 15 || calls != 7) return 4;
    puts("x86_shrink_wrap_guard: ok");
    return 0;
}
