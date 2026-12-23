#include <limits.h>
#include <stdio.h>

struct div_case { unsigned long long n, d, q, r; };
struct div_result { unsigned long long q, r; };
extern void call_uldivmod(unsigned long long n, unsigned long long d,
                        struct div_result *out);

static const struct div_case cases[] = {
#include "div_vectors.h"
};
static volatile unsigned long long sample_integer = ULLONG_MAX;
static volatile double sample_float = 3.125;

#ifdef ZC_TEST_DIV0_OVERRIDE
static volatile unsigned long long div0_arg;
long long __aeabi_ldiv0(long long value) {
    div0_arg = (unsigned long long)value;
    return 77;
}
#endif

int main(void) {
    struct div_result out;
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        call_uldivmod(cases[i].n, cases[i].d, &out);
        if (out.q != cases[i].q || out.r != cases[i].r) return 1;
    }
#ifndef ZC_TEST_SKIP_DEFAULT_DIV0
    call_uldivmod(0, 0, &out);
#ifdef ZC_TEST_DIV0_OVERRIDE
    if (out.q != 77 || out.r != 0 || div0_arg != 0) return 2;
#else
    if (out.q != 0 || out.r != 0) return 2;
#endif
    call_uldivmod(42, 0, &out);
#ifdef ZC_TEST_DIV0_OVERRIDE
    if (out.q != 77 || out.r != 42 || div0_arg != ULLONG_MAX) return 3;
#else
    if (out.q != ULLONG_MAX || out.r != 42) return 3;
#endif
#endif
    return printf("%llu %.3f\n", sample_integer, sample_float) != 27;
}
