/* Specifiers and qualifiers around `_Complex` may come in any order, and a
 * suffix-`_Complex` long double member has the full object size. */
#define IS(e, T) _Generic(e, T: 1, default: 0)

double const _Complex g1 = 1;
_Complex const double g2 = 2;
double _Complex const g3 = 3;

struct s {
    double const _Complex *p;
    _Complex const double *q;
    long double _Complex *lp;
    double _Complex const v;
};
struct wide { char c; long double _Complex m[2]; };

_Static_assert(sizeof(struct wide) == __builtin_offsetof(struct wide, m) + 4 * sizeof(long double),
               "long double _Complex members keep both parts");
_Static_assert(sizeof(double const _Complex) == 2 * sizeof(double), "qualifier before _Complex");
_Static_assert(sizeof(_Complex const double) == 2 * sizeof(double), "qualifier after _Complex");

static int params(double const _Complex *a, _Complex const double *b) {
    return IS(a, const double _Complex *) && IS(b, const double _Complex *);
}

int main(void) {
    double _Complex z = 5;
    double const _Complex *a = &z;
    _Complex const double *b = &z;
    double const _Complex c = 2;
    _Complex const double d = 3;
    long const double _Complex l = 4;
    double volatile _Complex w = 6;
    struct s s = {&z, &z, 0, 7};
    static float const _Complex sf = 8;

    if (!params(a, b) || !IS(a, const double _Complex *) || !IS(&d, const double _Complex *)) return 1;
    if (!IS(&l, const long double _Complex *) || !IS(&w, volatile double _Complex *)) return 2;
    if (!IS(s.p, const double _Complex *) || !IS(&s.v, const double _Complex *)) return 3;
    if (sizeof c != 16 || sizeof d != 16 || sizeof l != 2 * sizeof(long double) || sizeof sf != 8) return 4;
    if (__real__ *a != 5 || __real__ *b != 5 || __real__ c != 2 || __real__ d != 3) return 5;
    if (__real__ g1 != 1 || __real__ g2 != 2 || __real__ g3 != 3) return 6;
    if (__real__ l != 4 || __real__ w != 6 || __real__ s.v != 7 || __real__ sf != 8) return 7;
    return 0;
}
