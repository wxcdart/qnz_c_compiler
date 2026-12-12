/* ABI interop s29: fixed long-double provider compiled by GCC. */
/* flags: none */
long double gc_ld1(long double a) { return a; }
long double gc_ld3(long double a, long double b, long double c) {
    return a + b + c;
}
long double gc_ldmix(int i, double d, long double a, int j, double e,
                     long double b) {
    return i + d + a + j + e + b;
}
_Complex long double gc_ldcx(_Complex long double z, long double a) {
    return z + a;
}
long double gc_ldret(long double a) { return a; }
