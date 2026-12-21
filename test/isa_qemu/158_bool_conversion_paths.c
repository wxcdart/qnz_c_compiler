/* Sprint 972: _Bool conversion (value != 0) through a _Bool pointer,
 * _Bool bit-field assignment/compound, and global/static initializers
 * from floating constants, on every target. */
#include <stdio.h>
#include <math.h>

struct S { _Bool bf:1; unsigned x:7; };
struct W { unsigned long long a:63; _Bool bf:1; };

_Bool g_half = 0.5, g_nan = NAN, g_nz = -0.0;
struct S g_s = {2, 9};

int main(void) {
    volatile double half = 0.5, nan = NAN, nz = -0.0;
    _Bool b = 0;
    _Bool *p = &b;
    *p = half;
    int r1 = b;
    *p = nz;
    int r2 = b;
    b = 0;
    *p += half;
    int r3 = b;
    struct S s = {0.5, 9};
    int r4 = s.bf;
    s.bf = 2;
    int r5 = s.bf;
    s.bf = 0;
    s.bf += half;
    int r6 = s.bf;
    s.bf = nan;
    int r7 = s.bf;
    struct W w = {5, 2};
    int r8 = w.bf;
    w.bf = 0;
    w.bf += half;
    int r9 = w.bf;
    static _Bool sb = 0.5;
    printf("%d%d%d %d%d%d%d %d%d %d%d%d %d %u %llu\n",
           r1, r2, r3, r4, r5, r6, r7, r8, r9,
           g_half, g_nan, g_nz, sb, s.x, (unsigned long long)w.a);
    printf("%d %u\n", g_s.bf, g_s.x);
    return 0;
}
