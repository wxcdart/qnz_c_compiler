/* Sprint 749: l/L literal type in unevaluated contexts. */
_Static_assert(sizeof(7.5L) == sizeof(long double), "long double literal");
_Static_assert(sizeof(1.0iL) == sizeof(_Complex long double), "complex long double literal");
_Static_assert(_Alignof(7.5L) == _Alignof(long double), "long double literal align");
_Static_assert(sizeof(typeof(7.5L)) == sizeof(long double), "typeof long double literal");
_Static_assert(sizeof(7.5) == sizeof(double), "double literal");
_Static_assert(sizeof(7.5f) == sizeof(float), "float literal");
_Static_assert(sizeof(1.0i) == sizeof(_Complex double), "complex double literal");
_Static_assert(sizeof(1.0if) == sizeof(_Complex float), "complex float literal");
_Static_assert(sizeof(-7.5L) == sizeof(long double), "negated long double literal");
_Static_assert(sizeof(7.5L + 1) == sizeof(long double), "long double arithmetic");
_Static_assert(sizeof(1 + 7.5L) == sizeof(long double), "long double arithmetic rhs");
_Static_assert(sizeof(1.0iL + 1.0) == sizeof(_Complex long double), "complex long double arithmetic");
_Static_assert(sizeof(1.5 + 1) == sizeof(double), "double arithmetic");
_Static_assert(sizeof(1.5f + 1) == sizeof(float), "float arithmetic");
_Static_assert(sizeof(1LL + 1) == sizeof(long long), "long long arithmetic");
_Static_assert(sizeof(1 ? 7.5L : 1.0) == sizeof(long double), "conditional long double");

static int sized[(int)sizeof(7.5L)];

int main(void) {
    return sizeof(sized) != sizeof(long double) * sizeof(int);
}
