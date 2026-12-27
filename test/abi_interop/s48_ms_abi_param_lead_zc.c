/* Provider compiled by ZeroCC: every prototype leads a parameter with ms_abi. */
#define MS __attribute__((ms_abi))
int zc_proto(MS double (*f)(double), double arg, double *out);
int zc_proto(MS double (*f)(double), double arg, double *out) {
    *out = f(arg);
    return 1;
}
int zc_two(double MS (*f)(double), const MS double (*g)(double), double arg, double *out);
int zc_two(double MS (*f)(double), const MS double (*g)(double), double arg, double *out) {
    out[0] = f(arg);
    out[1] = g(arg);
    return 1;
}
int (*zc_pick(void))(MS double (*f)(double), double, double *);
int (*zc_pick(void))(MS double (*f)(double), double, double *) { return zc_proto; }
MS int zc_own(MS double (*f)(double), double arg, double *out);
MS int zc_own(MS double (*f)(double), double arg, double *out) {
    *out = f(arg);
    return 1;
}
