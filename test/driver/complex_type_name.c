/* A suffix-`_Complex` type name with a `*` is a pointer to complex, in
 * `_Generic`, casts, sizeof and __builtin_types_compatible_p. */
#define IS(e, T) _Generic(e, T: 1, default: 0)

int main(void) {
    double _Complex z = 1 + 2.0i;
    float _Complex f;
    long double _Complex l;
    const double _Complex *cz = &z;
    void *v = &z;

    if (!IS(&z, double _Complex *) || !IS(&f, float _Complex *) || !IS(&l, long double _Complex *)) return 1;
    if (!IS(cz, const double _Complex *) || !IS(cz, double _Complex const *) || IS(cz, double _Complex *)) return 2;
    if (IS(&z, double *) || IS(&z, float _Complex *)) return 3;

    double _Complex *q = (double _Complex *)v;
    double _Complex **pp = (double _Complex **)&q;
    if (__imag__ *(double _Complex *)v != 2 || __imag__ *q != 2 || __imag__ **pp != 2) return 4;

    if (sizeof(double _Complex *) != sizeof(void *) || sizeof(*(double _Complex *)v) != 2 * sizeof(double)) return 5;
    if (sizeof(*(const float _Complex *)v) != 2 * sizeof(float) || sizeof(double _Complex *[3]) != 3 * sizeof(void *)) return 6;
    if (!__builtin_types_compatible_p(double _Complex *, _Complex double *)) return 7;
    if (__builtin_types_compatible_p(double _Complex *, double *)) return 8;
    return 0;
}
