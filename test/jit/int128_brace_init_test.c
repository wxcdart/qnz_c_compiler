/* Brace-initialized __int128 values must keep their high half.
 *
 * Regression coverage for three distinct drops, all reproduced on
 * ef0dac29:
 *  - the file-scope/static brace walker evaluated each element with
 *    the int64 constant evaluator (folding `(x << 64)` away) and its
 *    high-half write was gated on a width that target resolution
 *    clamps to 8, so array elements and struct members alike stored
 *    a zero/sign-extension high half instead of the real one;
 *  - the local (runtime) initializer stores capped the element size
 *    at 8 bytes the same way;
 *  - a struct member declared through a __int128 typedef was recorded
 *    as TYPE_STRUCT by the member parser, so tag-keyed consumers
 *    treated the 16-byte scalar as an aggregate.
 * Scalar __int128 initializers were always correct. */
#include <stdio.h>

typedef unsigned __int128 u128;
typedef __int128 i128;

static u128 g_arr[2] = {((u128)1 << 64) | 1, ((u128)3 << 64) | 2};
static i128 g_neg[1] = {-5};
static u128 g_desig[3] = {[2] = ((u128)9 << 64) | 9};

struct SDir { int x; unsigned __int128 v; __int128 w; };
static struct SDir g_sd = {1, ((unsigned __int128)7 << 64) | 7, -1};
struct STyp { int x; u128 v; i128 w; };
static struct STyp g_st = {1, ((u128)7 << 64) | 7, -1};
union U128 { u128 v; unsigned long long p[2]; };
static union U128 g_u = {((u128)11 << 64) | 11};

static int check(const char *what, unsigned long long got,
                 unsigned long long want) {
    if (got != want) {
        printf("FAIL %s: got %llu want %llu\n", what, got, want);
        return 1;
    }
    return 0;
}

int main(void) {
    int f = 0;
    u128 l_arr[2] = {((u128)1 << 64) | 1, ((u128)3 << 64) | 2};
    i128 l_neg[1] = {-5};
    u128 l_desig[3] = {[2] = ((u128)9 << 64) | 9};
    u128 l_mix[3] = {5, (u128)-1, 18446744073709551615ULL};
    struct SDir l_sd = {1, ((unsigned __int128)7 << 64) | 7, -1};
    struct STyp l_st = {1, ((u128)7 << 64) | 7, -1};
    static u128 s_arr[1] = {((u128)13 << 64) | 13};

    f += check("g_arr[0] hi", (unsigned long long)(g_arr[0] >> 64), 1);
    f += check("g_arr[1] hi", (unsigned long long)(g_arr[1] >> 64), 3);
    f += check("g_neg hi", (unsigned long long)(g_neg[0] >> 64),
               18446744073709551615ULL);
    f += check("g_desig hi", (unsigned long long)(g_desig[2] >> 64), 9);
    f += check("g_sd.v hi", (unsigned long long)(g_sd.v >> 64), 7);
    f += check("g_sd.w hi", (unsigned long long)(g_sd.w >> 64),
               18446744073709551615ULL);
    f += check("g_st.v hi", (unsigned long long)(g_st.v >> 64), 7);
    f += check("g_st.w hi", (unsigned long long)(g_st.w >> 64),
               18446744073709551615ULL);
    f += check("g_u hi", g_u.p[1], 11);

    f += check("l_arr[0] hi", (unsigned long long)(l_arr[0] >> 64), 1);
    f += check("l_arr[1] hi", (unsigned long long)(l_arr[1] >> 64), 3);
    f += check("l_neg hi", (unsigned long long)(l_neg[0] >> 64),
               18446744073709551615ULL);
    f += check("l_desig hi", (unsigned long long)(l_desig[2] >> 64), 9);
    f += check("l_mix[0] hi", (unsigned long long)(l_mix[0] >> 64), 0);
    f += check("l_mix[1] hi", (unsigned long long)(l_mix[1] >> 64),
               18446744073709551615ULL);
    f += check("l_mix[2] hi", (unsigned long long)(l_mix[2] >> 64), 0);
    f += check("l_sd.v hi", (unsigned long long)(l_sd.v >> 64), 7);
    f += check("l_st.v hi", (unsigned long long)(l_st.v >> 64), 7);
    f += check("l_st.w hi", (unsigned long long)(l_st.w >> 64),
               18446744073709551615ULL);
    f += check("s_arr hi", (unsigned long long)(s_arr[0] >> 64), 13);

    if (f == 0) printf("int128_brace_init_test: all ok\n");
    return f;
}
