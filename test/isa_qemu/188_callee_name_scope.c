/* A call binds to the innermost declaration of the name. A function-pointer
 * parameter or local hides a same-named function, and a nested function is
 * invisible outside the function that declares it (Sprint 1311). */
int printf(const char *, ...);

typedef struct { int a, b; } pair;

static int top(int k) { return k + 1; }
static int twice(int k) { return k * 2; }
static int narrow(int k) { return k; }
static double half(int k) { return k / 2.0; }
static pair make_pair(int k) { pair p = { k, k + 1 }; return p; }

static int (*gp)(int) = twice;

/* `g` is also a nested function of main: this `g` is the parameter. */
static int apply(int (*g)(pair, int), pair v) { return g(v, 5); }

static int by_param(int (*top)(int)) { return top(4) * 100 + (*top)(5); }

static int by_struct_param(pair (*narrow)(int)) {
    pair a[2] = { narrow(1), narrow(5) };
    return a[0].b * 10 + a[1].a;
}

static int unrelated_nested(void) {
    int gp(int k) { return k + 1000; }
    return gp(0);
}

static int by_local(void) {
    int (*top)(int) = twice;
    static int (*narrow)(int) = twice;
    int nest(void) { return top(5); }
    return top(4) * 10000 + narrow(6) * 100 + nest();
}

int main(void) {
    int cap = 3;
    int g(pair p, int k) { return p.a + p.b * 10 + cap * 100 + k * 1000; }
    pair v = { 1, 2 };
    printf("%d\n", apply(g, v));
    printf("%d %d\n", by_param(twice), by_struct_param(make_pair));
    printf("%d %d\n", by_local(), top(4));
    printf("%d %d\n", gp(21), unrelated_nested());
    {
        double (*top)(int) = half;
        __typeof__(top(5)) d = top(5);
        printf("%.2f %d %d\n", d, (int)sizeof(top(5)),
               _Generic(top(1), double: 1, default: 0));
    }
    return 0;
}
