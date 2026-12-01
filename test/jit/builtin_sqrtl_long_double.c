/* Regression: __builtin_sqrtl(x) returned garbage. sqrtl was missing from
 * the libm alias table and the semantic return table, and a long double
 * return from a host libm routine (x87 ST0) was read from xmm0. Long
 * double libm builtins now pass an 80-bit argument and pop ST0.
 * Expected exit code 0. */
#if defined(__GNUC__) && !defined(__ZEROCC__)
#pragma GCC optimize("no-math-errno")
#endif
int main(void) {
    long double d = 2.25L;
    long double r = __builtin_sqrtl(d);
    long double s = __builtin_sqrtl(r * r);
    double w = (double)__builtin_sqrtl(16.0L) + 1.0;
    if (r != 1.5L) return 1;
    if (s != 1.5L) return 2;
    if (w != 5.0) return 3;
    return 0;
}
