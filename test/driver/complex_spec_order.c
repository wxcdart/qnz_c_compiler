/* `const`/`volatile` may sit anywhere among the specifiers of a complex type,
 * including a local pointer to a function that returns one. */
#define IS(e, T) _Generic(e, T: 1, default: 0)

double const _Complex g1 = 1;
_Complex const double g2 = 2;
double _Complex const g3 = 3;

struct s {
    double const _Complex *p;
    _Complex const double *q;
    double _Complex const v;
};

_Static_assert(sizeof(double const _Complex) == 2 * sizeof(double), "qualifier before _Complex");
_Static_assert(sizeof(_Complex const double) == 2 * sizeof(double), "qualifier after _Complex");

static int params(double const _Complex *a, _Complex const double *b) {
    return __real__ *a + __real__ *b;
}
double const _Complex ret_suffix(void) { return 8; }
_Complex const double ret_prefix(void) { return 9; }
static long double _Complex wide(long double x) { return x; }
static double _Complex narrow(double x) { return x; }

int main(void) {
    double _Complex z = 5;
    double const _Complex *a = &z;
    _Complex const double *b = &z;
    double const _Complex c = 2;
    _Complex const double d = 3;
    long const double _Complex l = 4;
    double volatile _Complex w = 6;
    struct s s = {&z, &z, 7};
    static float const _Complex sf = 8;
    long double const _Complex (*lf)(long double) = wide;
    double _Complex const (*df)(double) = narrow;

    if (params(a, b) != 10) return 1;
    if (!IS(a, const _Complex double *) || !IS(&d, const _Complex double *)) return 2;
    if (!IS(&w, volatile _Complex double *) || !IS(s.p, const _Complex double *)) return 3;
    if (sizeof c != 16 || sizeof d != 16 || sizeof l != 2 * sizeof(long double) || sizeof sf != 8) return 4;
    if (__real__ *a != 5 || __real__ *b != 5 || __real__ c != 2 || __real__ d != 3) return 5;
    if (__real__ g1 != 1 || __real__ g2 != 2 || __real__ g3 != 3) return 6;
    if (__real__ l != 4 || __real__ w != 6 || __real__ s.v != 7 || __real__ sf != 8) return 7;
    if (__real__ ret_suffix() != 8 || __real__ ret_prefix() != 9) return 8;
    if (__real__ lf(10) != 10 || __real__ df(11) != 11) return 9;
    return 0;
}
