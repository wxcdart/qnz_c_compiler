typedef double (*Callback)(double);
struct Direct { double (*const *funcs)(double); };
struct Aliased { Callback const *funcs; };
union Deep { double (*const *volatile *funcs)(double); int marker; };

static double plus_one(double x) { return x + 1.0; }
static double plus_two(double x) { return x + 2.0; }
static double (*const table[])(double) = {plus_one, plus_two};

int main(void) {
    struct Direct x = {0};
    struct Aliased y = {0};
    union Deep z = {0};
    double (*const *volatile middle)(double) = table;
    x.funcs = table;
    y.funcs = table;
    z.funcs = &middle;
    return x.funcs[0](2.0) != 3.0 || y.funcs[1](2.0) != 4.0 ||
           (*z.funcs)[1](3.0) != 5.0;
}
