/* test/jit/libgcc_replacement.c — Differential test for libgcc replacements
 * in zero_rt (task 7.1a): __muldc3, __mulsc3, __mulxc3, __popcountdi2.
 *
 * These functions replace libgcc helpers that zerocc's own objects and
 * musl libc.a reference. They must be bit-exact with host gcc's libgcc,
 * including ISO C99 Annex G.5.1 special-value handling for complex multiply.
 *
 * Compiled with host gcc (make test) and zerocc -O0..-O3 (make test-opt);
 * expected exit code 0.
 */

#include <stdio.h>
#include <math.h>

/* Forward declarations of the libgcc replacement symbols. */
float _Complex __mulsc3(float a, float b, float c, float d);
double _Complex __muldc3(double a, double b, double c, double d);
long double _Complex __mulxc3(long double a, long double b,
                              long double c, long double d);
int __popcountdi2(long long a);

static int failures = 0;

#define CHECK(cond, msg)                                              \
    do {                                                              \
        if (!(cond)) {                                                \
            printf("FAIL: %s (line %d)\n", msg, __LINE__);            \
            failures++;                                               \
        }                                                             \
    } while (0)

#define CHECK_CMPLX_FLOAT(z, er, ei, msg)                             \
    do {                                                              \
        float _Complex _z = (z);                                      \
        if (!(__real__ _z == (er) && __imag__ _z == (ei))) {          \
            printf("FAIL: %s (line %d): got (%f,%f) expected (%f,%f)\n",\
                   msg, __LINE__, __real__ _z, __imag__ _z,           \
                   (er), (ei));                                       \
            failures++;                                               \
        }                                                             \
    } while (0)

#define CHECK_CMPLX_DOUBLE(z, er, ei, msg)                            \
    do {                                                              \
        double _Complex _z = (z);                                     \
        if (!(__real__ _z == (er) && __imag__ _z == (ei))) {          \
            printf("FAIL: %s (line %d): got (%f,%f) expected (%f,%f)\n",\
                   msg, __LINE__, __real__ _z, __imag__ _z,           \
                   (er), (ei));                                       \
            failures++;                                               \
        }                                                             \
    } while (0)

#define CHECK_CMPLX_LONGDOUBLE(z, er, ei, msg)                        \
    do {                                                              \
        long double _Complex _z = (z);                                \
        if (!(__real__ _z == (er) && __imag__ _z == (ei))) {          \
            printf("FAIL: %s (line %d): got (%Lf,%Lf) expected (%Lf,%Lf)\n",\
                   msg, __LINE__, __real__ _z, __imag__ _z,           \
                   (er), (ei));                                       \
            failures++;                                               \
        }                                                             \
    } while (0)

int main(void)
{
    /* ---- __mulsc3: complex float multiply ---- */

    /* Normal cases: (a+bi)*(c+di) = (ac-bd) + (ad+bc)i */
    CHECK_CMPLX_FLOAT(__mulsc3(1.0f, 2.0f, 3.0f, 4.0f),
                      -5.0f, 10.0f, "mulsc3 normal");
    CHECK_CMPLX_FLOAT(__mulsc3(0.0f, 0.0f, 5.0f, 6.0f),
                      0.0f, 0.0f, "mulsc3 zero");
    CHECK_CMPLX_FLOAT(__mulsc3(1.0f, 0.0f, 1.0f, 0.0f),
                      1.0f, 0.0f, "mulsc3 identity");
    CHECK_CMPLX_FLOAT(__mulsc3(0.0f, 1.0f, 0.0f, 1.0f),
                      -1.0f, 0.0f, "mulsc3 i*i");
    CHECK_CMPLX_FLOAT(__mulsc3(-1.0f, 2.0f, 3.0f, -4.0f),
                      5.0f, 10.0f, "mulsc3 negatives");

    /* Annex G.5.1: NaN handling */
    {
        float _Complex r = __mulsc3(NAN, 1.0f, 2.0f, 3.0f);
        CHECK(isnan(__real__ r) && isnan(__imag__ r), "mulsc3 NaN*a");
    }
    {
        float _Complex r = __mulsc3(1.0f, 2.0f, NAN, 3.0f);
        CHECK(isnan(__real__ r) && isnan(__imag__ r), "mulsc3 a*NaN");
    }

    /* Annex G.5.1: Inf * 0 = NaN */
    {
        float _Complex r = __mulsc3(INFINITY, 0.0f, 1.0f, 0.0f);
        CHECK(isnan(__real__ r) || isnan(__imag__ r), "mulsc3 Inf*0");
    }
    {
        float _Complex r = __mulsc3(0.0f, 0.0f, INFINITY, 1.0f);
        CHECK(isnan(__real__ r) || isnan(__imag__ r), "mulsc3 0*Inf");
    }

    /* ---- __muldc3: complex double multiply ---- */

    CHECK_CMPLX_DOUBLE(__muldc3(1.0, 2.0, 3.0, 4.0),
                       -5.0, 10.0, "muldc3 normal");
    CHECK_CMPLX_DOUBLE(__muldc3(0.0, 0.0, 5.0, 6.0),
                       0.0, 0.0, "muldc3 zero");
    CHECK_CMPLX_DOUBLE(__muldc3(1.0, 0.0, 1.0, 0.0),
                       1.0, 0.0, "muldc3 identity");
    CHECK_CMPLX_DOUBLE(__muldc3(0.0, 1.0, 0.0, 1.0),
                       -1.0, 0.0, "muldc3 i*i");
    CHECK_CMPLX_DOUBLE(__muldc3(-1.0, 2.0, 3.0, -4.0),
                       5.0, 10.0, "muldc3 negatives");

    /* NaN handling */
    {
        double _Complex r = __muldc3(NAN, 1.0, 2.0, 3.0);
        CHECK(isnan(__real__ r) && isnan(__imag__ r), "muldc3 NaN*a");
    }
    {
        double _Complex r = __muldc3(1.0, 2.0, NAN, 3.0);
        CHECK(isnan(__real__ r) && isnan(__imag__ r), "muldc3 a*NaN");
    }

    /* Inf * 0 = NaN */
    {
        double _Complex r = __muldc3(INFINITY, 0.0, 1.0, 0.0);
        CHECK(isnan(__real__ r) || isnan(__imag__ r), "muldc3 Inf*0");
    }

    /* ---- __mulxc3: complex long double multiply ---- */

    CHECK_CMPLX_LONGDOUBLE(__mulxc3(1.0L, 2.0L, 3.0L, 4.0L),
                           -5.0L, 10.0L, "mulxc3 normal");
    CHECK_CMPLX_LONGDOUBLE(__mulxc3(0.0L, 0.0L, 5.0L, 6.0L),
                           0.0L, 0.0L, "mulxc3 zero");
    CHECK_CMPLX_LONGDOUBLE(__mulxc3(1.0L, 0.0L, 1.0L, 0.0L),
                           1.0L, 0.0L, "mulxc3 identity");
    CHECK_CMPLX_LONGDOUBLE(__mulxc3(0.0L, 1.0L, 0.0L, 1.0L),
                           -1.0L, 0.0L, "mulxc3 i*i");
    CHECK_CMPLX_LONGDOUBLE(__mulxc3(-1.0L, 2.0L, 3.0L, -4.0L),
                           5.0L, 10.0L, "mulxc3 negatives");

    /* NaN handling */
    {
        long double _Complex r = __mulxc3(NAN, 1.0L, 2.0L, 3.0L);
        CHECK(isnan(__real__ r) && isnan(__imag__ r), "mulxc3 NaN*a");
    }

    /* ---- __popcountdi2 ---- */

    CHECK(__popcountdi2(0LL) == 0, "popcount 0");
    CHECK(__popcountdi2(1LL) == 1, "popcount 1");
    CHECK(__popcountdi2(255LL) == 8, "popcount 255");
    CHECK(__popcountdi2(256LL) == 1, "popcount 256");
    CHECK(__popcountdi2(0xFFFFFFFFFFFFFFFFLL) == 64, "popcount all ones");
    CHECK(__popcountdi2(0xAAAAAAAAAAAAAAAALL) == 32, "popcount alternating");
    CHECK(__popcountdi2(-1LL) == 64, "popcount -1");
    CHECK(__popcountdi2(-2LL) == 63, "popcount -2");

    if (failures == 0) {
        printf("All libgcc replacement tests passed.\n");
        return 0;
    }
    printf("%d test(s) failed.\n", failures);
    return 1;
}
