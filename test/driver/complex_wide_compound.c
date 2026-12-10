/* File-scope wide complex objects are valid on ILP32, but compound
 * arithmetic on them must diagnose until it can preserve both words. */
#include <stdio.h>

static _Complex long long z = 4294967295LL + 100iLL;
static _Complex long long y = 2LL + 9iLL;

int main(void) {
    z += y;
    printf("%lld %lld\n", __real__ z, __imag__ z);
    return 0;
}
