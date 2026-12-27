/* ABI interop: s46 long double returns leave the callee-saved registers alone
 * (shared main, compiled by BOTH compilers)
 * expect: from_int 5 1
 * expect: from_long 7 1
 * expect: from_uchar 9 1
 * expect: constant 11 1
 * expect: sum 13 1
 */
#include <stdio.h>
long double zc_from_int(int);
long double zc_from_long(long);
long double zc_from_uchar(unsigned char);
long double zc_constant(int);
long double zc_sum(int);
/* GCC-built: calls f with sentinels in rbx and r12-r15; 1 when all survive. */
int gc_preserves(long double (*f)(int), int arg, long double *out);
long double gc_long(int);
long double gc_uchar(int);
static void check(const char *name, long double (*f)(int), int arg) {
    long double v = 0;
    int kept = gc_preserves(f, arg, &v);
    printf("%s %d %d\n", name, (int)v, kept);
}
int main(void) {
    check("from_int", zc_from_int, 5);
    check("from_long", gc_long, 7);
    check("from_uchar", gc_uchar, 9);
    check("constant", zc_constant, 0);
    check("sum", zc_sum, 12);
    return 0;
}
