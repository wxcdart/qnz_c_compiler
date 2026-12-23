#include <math.h>
#include <stdio.h>

static volatile double sample = 3.125;
static float (*volatile call_acosf)(float) = acosf;
static float (*volatile call_fmaf)(float, float, float) = fmaf;
static long (*volatile call_lrintf)(float) = lrintf;
static long long (*volatile call_llrintf)(float) = llrintf;

#ifdef ZC_TEST_RV64_REFERENCE_CALLER
#include <float.h>

_Static_assert(sizeof(long double) == 16 && LDBL_MANT_DIG == 113 &&
               LDBL_MAX_EXP == 16384, "reference caller must use binary128");

/* The independent LP64D compiler lowers these operations to real TFmode
 * calls against our runtime. Volatile stores keep both conversions. */
static volatile long double quad_value;

static int check_quad_abi(void) {
    quad_value = sample;
    quad_value = quad_value + 0.375L;
    return (double)quad_value == 3.5;
}
#endif

int main(void) {
#ifdef ZC_TEST_RV64_REFERENCE_CALLER
    if (!check_quad_abi()) return 1;
#endif
    float angle = call_acosf(0.0f);
    if (!(angle > 1.57079f && angle < 1.57080f)) return 2;
    if (call_fmaf(2.0f, 3.0f, 4.0f) != 10.0f) return 3;
    if (call_lrintf(2.25f) != 2L || call_llrintf(-2.25f) != -2LL) return 4;
    /* The return count alone cannot distinguish 3.125 from 0.000. */
    return printf("%.3f\n", sample) != 6;
}
