/* Sprint 1497: 32-byte vectors as arguments, variadic arguments, record
 * members and nested-function parameters. */
#include <stdarg.h>
#include <stdio.h>

typedef int v8si __attribute__((vector_size(32)));
struct rec { v8si v; };

static int sum(v8si v) {
    int s = 0;
    for (int i = 0; i < 8; i++) s = s * 3 + v[i];
    return s;
}

__attribute__((noinline)) static int after_int(int a, v8si v, int b) {
    return a * 100000 + sum(v) + b;
}

__attribute__((noinline)) static int member(int a, struct rec r, int b) {
    return a * 100000 + sum(r.v) + b;
}

__attribute__((noinline)) static void va(int n, ...) {
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        v8si v = va_arg(ap, v8si);
        int tag = va_arg(ap, int);
        printf("va %d %d\n", sum(v), tag);
    }
    va_end(ap);
}

static int call(int (*g)(int, v8si, int, v8si, int), v8si a, v8si b) {
    return g(1, a, 2, b, 3);
}

int main(void) {
    v8si a = {1, 2, 3, 4, 5, 6, 7, 8}, b = {8, 7, 6, 5, 4, 3, 2, 1};
    struct rec r = {b};
    int cap = 7;
    int inner(int i, v8si x, int j, v8si y, int k) {
        return i + sum(x) * 3 + j + sum(y) + k + cap;
    }
    printf("%d %d %d\n", after_int(4, a, 5), member(6, r, 7), call(inner, a, b));
    va(3, a, 1, b, 2, a, 3);
    return 0;
}
