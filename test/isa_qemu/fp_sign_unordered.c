/* Sprint 1562: the fabs builtins kept the sign on 32-bit targets, and
 * __builtin_isunordered answered a != b on RISC-V. */
#include <stdio.h>

static volatile double dm = -2.25, dp = 3.5, dnz = -0.0, dz = 0.0;
static volatile float fm = -0.5f;

int main(void) {
    double nan = dz / dz;
    printf("fabs=%.2f fabsf=%.2f sign_negzero=%d\n", __builtin_fabs(dm),
           (double)__builtin_fabsf(fm), __builtin_signbit(__builtin_fabs(dnz)) != 0);
    printf("unord=%d%d%d%d\n", __builtin_isunordered(dp, dm), __builtin_isunordered(nan, dm),
           __builtin_isunordered(dm, nan), __builtin_isunordered(nan, nan));
    return 0;
}
