/* Sprint 588: signaling NaNs survive unnamed long-double arguments and
 * long-double returns. Sprint 573 covered named scalar arguments; the
 * unnamed, complex, struct-member and ST0 return conversions quieted them. */
#include <stdarg.h>
#include <stdio.h>

struct one_ld { long double x; };
struct two_ld { long double x; int n; };

static int failures;
static void check(const char *name, long double x, int signaling, int sign) {
    if (__builtin_issignaling(x) != signaling ||
        !!__builtin_signbit(x) != sign) {
        printf("FAIL %s sig=%d sign=%d\n", name,
               __builtin_issignaling(x), !!__builtin_signbit(x));
        failures++;
    }
}

__attribute__((noinline)) static int va_mask(int n, ...) {
    va_list ap;
    va_start(ap, n);
    int mask = 0;
    for (int i = 0; i < n; i++)
        mask = mask * 2 + __builtin_issignaling(va_arg(ap, long double));
    va_end(ap);
    return mask;
}

__attribute__((noinline)) static int va_complex_mask(int n, ...) {
    va_list ap;
    va_start(ap, n);
    _Complex long double x = va_arg(ap, _Complex long double);
    va_end(ap);
    return __builtin_issignaling(__real__ x) +
           2 * __builtin_issignaling(__imag__ x);
}

__attribute__((noinline)) static int va_struct_mask(int n, ...) {
    va_list ap;
    va_start(ap, n);
    struct two_ld x = va_arg(ap, struct two_ld);
    va_end(ap);
    return __builtin_issignaling(x.x) + 2 * (x.n == 29);
}

__attribute__((noinline)) static long double ret_ld(long double x) {
    return x;
}

__attribute__((noinline)) static _Complex long double
ret_complex(_Complex long double x) {
    return x;
}

__attribute__((noinline)) static struct one_ld ret_one(struct one_ld x) {
    return x;
}

__attribute__((noinline)) static struct two_ld ret_two(struct two_ld x) {
    return x;
}

int main(void) {
    volatile long double s = __builtin_nansl("0x123");
    volatile long double q = __builtin_nanl("0x123");
    volatile long double neg_s = -__builtin_nansl("0x456");
    volatile _Complex long double cx, cq;
    __real__ cx = s;
    __imag__ cx = neg_s;
    __real__ cq = q;
    __imag__ cq = q;
    struct one_ld one = {s};
    struct two_ld two = {neg_s, 29};

    if (va_mask(3, s, q, 12.5L) != 4) failures++;
    if (va_mask(1, neg_s) != 1) failures++;
    if (va_complex_mask(1, cx) != 3) failures++;
    if (va_complex_mask(1, cq) != 0) failures++;
    if (va_struct_mask(1, two) != 3) failures++;

    check("ret-s", ret_ld(s), 1, 0);
    check("ret-q", ret_ld(q), 0, 0);
    check("ret-neg", ret_ld(neg_s), 1, 1);
    _Complex long double rc = ret_complex(cx);
    check("ret-cx-re", __real__ rc, 1, 0);
    check("ret-cx-im", __imag__ rc, 1, 1);
    check("ret-one", ret_one(one).x, 1, 0);
    struct two_ld rt = ret_two(two);
    check("ret-two", rt.x, 1, 1);
    if (rt.n != 29) failures++;

    printf("long_double_snan_unnamed_return: %s\n",
           failures ? "FAIL" : "ok");
    return failures != 0;
}
