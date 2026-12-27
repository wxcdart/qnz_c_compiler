/* ABI interop: s48 a parameter's leading ms_abi stays with the parameter
 * (shared main, compiled by BOTH compilers)
 * expect: proto 1 3
 * expect: two 1 3 3
 * expect: fptr 1 3
 * expect: own 1 3
 */
#include <stdio.h>
#define MS __attribute__((ms_abi))
MS double gc_inc(double);
int zc_proto(MS double (*f)(double), double arg, double *out);
int zc_two(double MS (*f)(double), const MS double (*g)(double), double arg, double *out);
int (*zc_pick(void))(MS double (*f)(double), double, double *);
MS int zc_own(MS double (*f)(double), double arg, double *out);
int main(void) {
    double v[2] = {0, 0};
    int r = zc_proto(gc_inc, 2, v);
    printf("proto %d %d\n", r, (int)v[0]);
    r = zc_two(gc_inc, gc_inc, 2, v);
    printf("two %d %d %d\n", r, (int)v[0], (int)v[1]);
    r = zc_pick()(gc_inc, 2, v);
    printf("fptr %d %d\n", r, (int)v[0]);
    r = zc_own(gc_inc, 2, v);
    printf("own %d %d\n", r, (int)v[0]);
    return 0;
}
