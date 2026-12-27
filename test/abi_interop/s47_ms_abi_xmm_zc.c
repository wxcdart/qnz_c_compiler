/* Provider compiled by ZeroCC: one function calls a System V function, which
 * may use every xmm register; one only does floating point of its own. */
#define MS __attribute__((ms_abi))
double gc_scramble(double);
MS double zc_busy(double a) {
    double b = a * 2, c = a * 3, d = a * 4, e = a * 5, h = a * 6, i = a * 7, j = a * 8, k = a * 9;
    double r = gc_scramble(a);
    return r + b + c + d + e + h + i + j + k;
}
MS double zc_leaf(double a) {
    double b = a * 2, c = a * 3, d = a * 4, e = a * 5, h = a * 6, i = a * 7, j = a * 8, k = a * 9;
    return 7.5 + b + c + d + e + h + i + j + k;
}
