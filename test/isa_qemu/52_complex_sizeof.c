/* Imaginary literals and arithmetic keep the complex domain in sizeof.
 * 16-byte integer complex results here are unevaluated, even on ILP32. */
#include <stdio.h>

static _Complex float f;
static _Complex double d;
static _Complex int a[2];
static _Complex short s;
static int calls;

static _Complex double bump(void) {
    ++calls;
    return 2.0 + 1.0i;
}

enum { int_sum = sizeof(a[0] + 2i), fp_product = sizeof(f * d) };
static char sized[sizeof(7iLL + 1)];

int main(void) {
    printf("%zu %zu %zu %zu\n", sizeof(7i), sizeof(7iLL), sizeof(0.5fi), sizeof(0.5i));
    printf("%zu %zu %zu %zu\n", sizeof(2 * f), sizeof(f + d), sizeof(d + f), sizeof(f / 3.0));
    printf("%zu %zu %zu %zu\n", sizeof(s + s), sizeof(s + 1), sizeof(a[0] == 2i), sizeof(sized));
    printf("%d %d %zu %zu\n", int_sum, fp_product, sizeof((f, d)), sizeof(f, d));
    printf("%zu %zu %d\n", sizeof(bump() + a[calls++]), sizeof f + 1, calls);
    printf("%zu %zu\n", sizeof 7i + 1, sizeof 0.5i - 1);
    return 0;
}
