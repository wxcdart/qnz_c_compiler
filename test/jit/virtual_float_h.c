/* Virtual float.h values (Sprint 1609): TRUE_MIN family, FLT_ROUNDS,
 * and the public DEC names under GCC's gating. */
#include <float.h>
#include <stdio.h>

_Static_assert(FLT_RADIX == 2 && FLT_MANT_DIG == 24 && FLT_DIG == 6, "flt dig");
_Static_assert(FLT_DECIMAL_DIG == 9 && DBL_DECIMAL_DIG == 17, "decimal dig");
_Static_assert(DBL_MANT_DIG == 53 && DBL_DIG == 15, "dbl dig");
_Static_assert(FLT_MIN_EXP == -125 && FLT_MAX_EXP == 128, "flt exp");
_Static_assert(DBL_MIN_EXP == -1021 && DBL_MAX_EXP == 1024, "dbl exp");
_Static_assert(FLT_HAS_SUBNORM == 1 && DBL_HAS_SUBNORM == 1, "has subnorm");
_Static_assert(LDBL_HAS_SUBNORM == 1, "ldbl has subnorm");
_Static_assert(FLT_EVAL_METHOD == 0, "eval method");
_Static_assert(DECIMAL_DIG == LDBL_DECIMAL_DIG, "decimal dig ldbl");

#if defined(__STDC_VERSION__) && __STDC_VERSION__ > 201710L && \
    defined(__DEC32_MANT_DIG__)
_Static_assert(DEC32_MANT_DIG == 7 && DEC64_MANT_DIG == 16, "dec mant");
_Static_assert(DEC128_MANT_DIG == 34 && DEC_EVAL_METHOD == 2, "dec128");
_Static_assert(DEC32_MIN_EXP == -94 && DEC32_MAX_EXP == 97, "dec32 exp");
_Static_assert(DEC64_MIN_EXP == -382 && DEC64_MAX_EXP == 385, "dec64 exp");
_Static_assert(DEC128_MIN_EXP == -6142 && DEC128_MAX_EXP == 6145, "dec128 exp");
#endif

int main(void) {
    volatile float fmin = FLT_MIN, ftiny = FLT_TRUE_MIN;
    volatile double dmin = DBL_MIN, dtiny = DBL_TRUE_MIN;
    volatile long double lmin = LDBL_MIN, ltiny = LDBL_TRUE_MIN;

    if (FLT_ROUNDS != 1)
        return 1;
    if (!(ftiny > 0.0f && ftiny < fmin))
        return 2;
    if (!(dtiny > 0.0 && dtiny < dmin))
        return 3;
    if (!(ltiny > 0.0L && ltiny < lmin))
        return 4;
    if (FLT_MAX <= 0.0f || DBL_MAX <= 0.0 || LDBL_MAX <= 0.0L)
        return 5;
    if (LDBL_MANT_DIG != __LDBL_MANT_DIG__ || LDBL_DIG != __LDBL_DIG__)
        return 6;
    printf("virtual_float_h: ok\n");
    return 0;
}
