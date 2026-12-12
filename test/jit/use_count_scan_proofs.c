/* Whole-function use counting (Sprint 523).
 * Three post-lowering proofs used to scan forward from a definition and
 * stop at the first apparent redefinition: promote_locals load-copy
 * forwarding, compare-branch fusion's boolean-dies-at-branch check, and
 * the immediate fold's single-use count. A use reached by jumping over
 * the redefinition, a loop-carried use, or (immediate fold) a call whose
 * packed arg count equals the constant's temp id truncated the scan and
 * could delete a live definition. These shapes keep a second use alive
 * across each hazard; every result must match gcc at -O0/-O2, AOT/JIT. */
#include <stdio.h>

volatile long va = 7, vb = 3;
volatile int vi = 5;

__attribute__((noinline)) static long sum16(long a, long b, long c, long d,
    long e, long f, long g, long h, long i, long j, long k, long l,
    long m, long n, long o, long p)
{
    return a + b + c + d + e + f + g + h + i + j + k + l + m + n + o + p;
}

/* Shared constant used on both sides of a 16-argument call: the call's
 * packed arg count must not truncate the constant's use count. */
__attribute__((noinline)) static long shared_const_across_call(long x)
{
    long k = 1000;
    long before = x + k;
    long mid = sum16(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16);
    long after = x * 2 + k;
    return before + mid + after;
}

/* Multi-use constant: folding one consumer must not delete the other. */
__attribute__((noinline)) static long multi_use_const(long x)
{
    long k = 4242;
    return (x + k) + (x - k) + (x ^ k);
}

/* Boolean used after the branch it controls: fusion must not kill it. */
__attribute__((noinline)) static long bool_used_after_branch(long a, long b)
{
    long s = 0;
    if (a < b) s += 10;
    s += (a < b) ? 1 : 2;
    if (a > b) s += 100;
    s += (a > b);
    return s;
}

/* Loop-carried boolean and constant uses (back-edge reaches the use). */
__attribute__((noinline)) static long loop_carried(long n)
{
    long s = 0;
    long k = 77;
    for (long i = 0; i < n; i++) {
        if (i < n - 1) s += k;
        s += (i < n - 1);
    }
    return s;
}

/* Promoted local loaded, used at a distance and across a goto that jumps
 * over an intervening assignment to another local. */
__attribute__((noinline)) static long promoted_jump_over(int c)
{
    long x = va + 100;
    long y = 1;
    long s = x + 1;
    if (c) goto use_x;
    y = 999;
    s += y;
use_x:
    s += x + y;
    return s;
}

/* Promoted local in a loop: load copy used across iterations. */
__attribute__((noinline)) static long promoted_loop(long n)
{
    long x = vb * 10;
    long s = 0;
    for (long i = 0; i < n; i++) {
        s += x + i;
        if (i == 2) x += 1;
    }
    return s;
}

int main(void)
{
    int ok = 1;
    ok &= shared_const_across_call(va) == (va + 1000) + 136 + (va * 2 + 1000);
    ok &= multi_use_const(va) == (va + 4242) + (va - 4242) + (va ^ 4242);
    ok &= bool_used_after_branch(va, vb) == 2 + 100 + 1;
    ok &= bool_used_after_branch(vb, va) == 10 + 1;
    ok &= loop_carried(vi) == 4 * 77 + 4;
    ok &= promoted_jump_over(1) == (va + 100 + 1) + (va + 100 + 1);
    ok &= promoted_jump_over(0) == (va + 100 + 1) + 999 + (va + 100 + 999);
    ok &= promoted_loop(vi) == 30 + 31 + 32 + 34 + 35;
    printf(ok ? "use_count_scan_proofs ok\n" : "use_count_scan_proofs FAIL\n");
    return ok ? 0 : 1;
}
