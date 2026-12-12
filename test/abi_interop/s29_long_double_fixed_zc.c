/* ABI interop s29: fixed long-double provider compiled by ZEROCC. */
/* flags: none */
long double zc_ld1(long double a) { return a; }
long double zc_ld3(long double a, long double b, long double c) {
    return a + b + c;
}
long double zc_ldmix(int i, double d, long double a, int j, double e,
                     long double b) {
    return i + d + a + j + e + b;
}
_Complex long double zc_ldcx(_Complex long double z, long double a) {
    return z + a;
}
long double zc_ldret(long double a) { return a; }
