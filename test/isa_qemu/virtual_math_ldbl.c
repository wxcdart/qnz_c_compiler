/* Sprint 1446: math.h long double musl signatures. */
#include <math.h>
#include <stdio.h>

#define SIG(name, ret, params) \
    _Static_assert(_Generic(&name, ret (*) params: 1, default: 0), #name)

SIG(acoshl, long double, (long double));
SIG(acosl, long double, (long double));
SIG(asinhl, long double, (long double));
SIG(asinl, long double, (long double));
SIG(atan2l, long double, (long double, long double));
SIG(atanhl, long double, (long double));
SIG(atanl, long double, (long double));
SIG(cbrtl, long double, (long double));
SIG(ceill, long double, (long double));
SIG(copysignl, long double, (long double, long double));
SIG(coshl, long double, (long double));
SIG(cosl, long double, (long double));
SIG(erfcl, long double, (long double));
SIG(erfl, long double, (long double));
SIG(exp2l, long double, (long double));
SIG(expl, long double, (long double));
SIG(expm1l, long double, (long double));
SIG(fabsl, long double, (long double));
SIG(fdiml, long double, (long double, long double));
SIG(floorl, long double, (long double));
SIG(fmal, long double, (long double, long double, long double));
SIG(fmaxl, long double, (long double, long double));
SIG(fminl, long double, (long double, long double));
SIG(fmodl, long double, (long double, long double));
SIG(frexpl, long double, (long double, int *));
SIG(hypotl, long double, (long double, long double));
SIG(ilogbl, int, (long double));
SIG(ldexpl, long double, (long double, int));
SIG(lgammal, long double, (long double));
SIG(llrintl, long long, (long double));
SIG(llroundl, long long, (long double));
SIG(log10l, long double, (long double));
SIG(log1pl, long double, (long double));
SIG(log2l, long double, (long double));
SIG(logbl, long double, (long double));
SIG(logl, long double, (long double));
SIG(lrintl, long, (long double));
SIG(lroundl, long, (long double));
SIG(modfl, long double, (long double, long double *));
SIG(nanl, long double, (const char *));
SIG(nearbyintl, long double, (long double));
SIG(nextafterl, long double, (long double, long double));
SIG(nexttoward, double, (double, long double));
SIG(nexttowardf, float, (float, long double));
SIG(nexttowardl, long double, (long double, long double));
SIG(powl, long double, (long double, long double));
SIG(remainderl, long double, (long double, long double));
SIG(remquol, long double, (long double, long double, int *));
SIG(rintl, long double, (long double));
SIG(roundl, long double, (long double));
SIG(scalblnl, long double, (long double, long));
SIG(scalbnl, long double, (long double, int));
SIG(sinhl, long double, (long double));
SIG(sinl, long double, (long double));
SIG(sqrtl, long double, (long double));
SIG(tanhl, long double, (long double));
SIG(tanl, long double, (long double));
SIG(tgammal, long double, (long double));
SIG(truncl, long double, (long double));

int main(void) {
#ifdef __x86_64__
    printf("%d %d %d %d %ld %d\n",
           (int)fabsl(-3.5L),
           (int)floorl(2.75L),
           (int)ceill(2.25L),
           (int)sqrtl(16.0L),
           lroundl(3.6L),
           ilogbl(8.0L));
#endif
    return 0;
}
