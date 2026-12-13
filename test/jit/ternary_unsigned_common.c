/* Ternary arms convert to the common type (Sprint 533, rotating-seed
 * fuzz seed 20261214209).  The common type of unsigned int and int is
 * unsigned int, so the signed arm -10830 becomes 4294956466 before
 * widening to long long.  Arms moved into the result temp raw, so the
 * sign-extended temp widened to -10830. */
#include <stdio.h>

volatile int v = 1;

int main(void)
{
    unsigned int u = 18647;
    int s = -10830;
    unsigned int a = (u >= s) ? u : s;
    long long b = (u >= s) ? u : s;
    long long c = (v ? s : u);
    long long d = (0 ? u : s);
    unsigned long e = (0 ? u : s);
    long long f = (v ? -7 : 3u);
    int ok = a == 4294956466u && b == 4294956466LL &&
             c == 4294956466LL && d == 4294956466LL &&
             e == 4294956466UL && f == 4294967289LL;
    printf("%u %lld %lld %lld %lu %lld ok=%d\n", a, b, c, d, e, f, ok);
    return ok ? 0 : 1;
}
