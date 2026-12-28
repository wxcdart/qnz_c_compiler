/* A parameter of function type is adjusted to a pointer to that function
 * (C99 6.7.6.3p8). */
#include <stdio.h>

static int sq(int x) { return x * x; }
static int *same(int *p) { return p; }
static double half(double x) { return x / 2; }

static int by_name(int f(int), int v) { return f(v) + (int)sizeof f; }

static int proto(int (int), int);
static int proto(int f(int), int v) { return f(v); }

static int returns_pointer(int *f(int *), int v) { return *f(&v); }

static double narrowed(double f(double), float v) { return f(v); }

static int assigned(int f(int), int v) {
    int (*p)(int) = f;
    f = sq;
    return p(v) + f(v + 1);
}

static int no_arguments(int f(void), int (*g)(int)) { return f() + g(2); }

static int seven(void) { return 7; }

static int (*choose(int x))(int) { (void)x; return sq; }

static int returns_function_pointer(int (*f(int))(int), int v) { return f(v)(v); }

static void sink(void f(const char *, ...)) { f("%d\n", 42); }

static void print(const char *fmt, ...) {
    (void)fmt;
    puts("print");
}

int main(void) {
    printf("%d %d\n", by_name(sq, 3), proto(sq, 4));
    printf("%d %g\n", returns_pointer(same, 5), narrowed(half, 3.0f));
    printf("%d %d\n", assigned(sq, 5), no_arguments(seven, sq));
    sink(print);
    printf("%d\n", returns_function_pointer(choose, 6));
    return 0;
}
