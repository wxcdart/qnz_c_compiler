/* Sprint 972: _Bool conversion (value != 0, C99 6.3.1.2) on the paths
 * that used to mask/truncate/store the FP bit pattern instead: deref
 * plain/compound, _Bool bit-field plain/compound/inc-dec/init, and
 * global/static scalar/array/member/bit-field initializers (including
 * NAN/INFINITY, which were rejected).  Local cast/init/assign/arg/
 * return/member were already correct (bool_float_cast.c). */
#include <stdio.h>
#include <math.h>
#include <complex.h>

struct S { _Bool b; _Bool bf:1; unsigned x:7; };
struct W { unsigned long long a:63; _Bool bf:1; };
struct W2 { unsigned long long a:64; _Bool bf:1; unsigned x:7; };

_Bool g_half = 0.5, g_nan = NAN, g_inf = INFINITY, g_nz = -0.0, g_two = 2;
_Bool g_arr[4] = {0.5, NAN, 0.0, 2};
struct S g_s = {0.5, 2, 9};
struct S g_s2 = {NAN, 0.5, 3};
static _Bool sg = 0.5;
int g_int_fp = 1.5;

int main(void) {
    volatile double half = 0.5, nan = NAN, inf = INFINITY, nz = -0.0;
    volatile float half_f = 0.5f;
    unsigned bad = 0;
#define CHECK(cond) do { if (!(cond)) bad++; } while (0)

    /* global/static initializers */
    CHECK(g_half == 1 && g_nan == 1 && g_inf == 1 && g_nz == 0 && g_two == 1);
    CHECK(g_arr[0] == 1 && g_arr[1] == 1 && g_arr[2] == 0 && g_arr[3] == 1);
    CHECK(g_s.b == 1 && g_s.bf == 1 && g_s.x == 9);
    CHECK(g_s2.b == 1 && g_s2.bf == 1 && g_s2.x == 3);
    CHECK(sg == 1 && g_int_fp == 1);
    {
        static _Bool s1 = 0.5, s2 = NAN, s3 = 2;
        static _Bool sa[3] = {0.5, NAN, 0};
        static struct S ss = {0.5, 2, 9};
        CHECK(s1 == 1 && s2 == 1 && s3 == 1);
        CHECK(sa[0] == 1 && sa[1] == 1 && sa[2] == 0);
        CHECK(ss.b == 1 && ss.bf == 1 && ss.x == 9);
    }

    /* deref plain and compound */
    {
        _Bool b = 0;
        _Bool *p = &b;
        *p = half;  CHECK(b == 1);
        *p = nz;    CHECK(b == 0);
        *p = nan;   CHECK(b == 1);
        *p = inf;   CHECK(b == 1);
        *p = half_f; CHECK(b == 1);
        b = 0; *p += half; CHECK(b == 1);
        b = 1; *p += -half; CHECK(b == 1);
        b = 1; *p -= nan; CHECK(b == 1);
        b = 0; *p *= half; CHECK(b == 0);
        int r = (*p = half);
        CHECK(r == 1 && b == 1);
        _Atomic _Bool ab = 0;
        _Atomic _Bool *ap = &ab;
        *ap = half; CHECK(ab == 1);
        /* integer deref from FP converts too (same funnel) */
        int i = 1;
        int *ip = &i;
        *ip += 1.5; CHECK(i == 2);
        *ip = half; CHECK(i == 0);
    }

    /* bit-field plain/compound/inc-dec, local init */
    {
        struct S s = {0.5, 2, 9};
        CHECK(s.b == 1 && s.bf == 1 && s.x == 9);
        struct S s2 = {NAN, 0.5, 3};
        CHECK(s2.b == 1 && s2.bf == 1 && s2.x == 3);
        struct S d = {.bf = 2, .x = 9};
        CHECK(d.bf == 1 && d.x == 9);
        s.bf = 2;    CHECK(s.bf == 1 && s.x == 9);
        s.bf = -1;   CHECK(s.bf == 1);
        s.bf = half; CHECK(s.bf == 1);
        s.bf = nz;   CHECK(s.bf == 0);
        s.bf = nan;  CHECK(s.bf == 1);
        s.bf = 0; s.bf += 2;    CHECK(s.bf == 1);
        s.bf = 0; s.bf += half; CHECK(s.bf == 1);
        s.bf = 1; s.bf += -half; CHECK(s.bf == 1);
        s.bf = 0; s.bf += nan;  CHECK(s.bf == 1);
        s.bf = 0; s.bf *= half; CHECK(s.bf == 0);
        int r = (s.bf = 2);
        CHECK(r == 1 && s.bf == 1);
        struct S *sp = &s;
        s.bf = 0; sp->bf = half; CHECK(s.bf == 1);
        s.bf = 0; sp->bf += half; CHECK(s.bf == 1);
        s.bf = 0; ++s.bf; CHECK(s.bf == 1);
        s.bf++;            CHECK(s.bf == 1);
        --s.bf;            CHECK(s.bf == 0);
        s.bf--;            CHECK(s.bf == 1);
        double _Complex ci = 0.5 * I, cz = 0.0;
        s.bf = 1; s.bf = cz; CHECK(s.bf == 0);
        s.bf = ci;           CHECK(s.bf == 1);
        s.bf = 0; s.bf += ci; CHECK(s.bf == 1);
    }

    /* wide-container bit-fields */
    {
        struct W w = {5, 2};
        CHECK(w.a == 5 && w.bf == 1);
        w.bf = 0; w.bf += half; CHECK(w.bf == 1);
        struct W2 w2 = {5, 0.5, 9};
        CHECK(w2.bf == 1 && w2.x == 9);
        w2.bf = 2; CHECK(w2.bf == 1 && w2.x == 9);
        w2.bf = 0; w2.bf += half; CHECK(w2.bf == 1);
    }

    printf("bool_conversion_paths bad=%u\n", bad);
    return (int)bad;
}
