/* Sprint 981: sizeof shift/bitwise/logical operands parse (type walker
 * levels), and _Thread_local brace initializers + comma declarators. */
#include <stdio.h>

struct S { int a; int b; };
struct F { float x; float y; };
_Thread_local struct S ts = {111, -222};
_Thread_local struct F tf = {1.25f, -2.5f};
_Thread_local int p = {5}, q = 7;

int main(int argc, char **argv) {
    (void)argv;
    long v = argc;
    struct B { unsigned a:4; } s = {3};
    printf("%zu %zu %zu %zu %d %d %f %d %d\n",
           sizeof(v << 1), sizeof(v & 3 | 2 ^ 1), sizeof(v && 1),
           sizeof(s.a + 1), ts.a, ts.b, (double)(tf.x - tf.y), p, q);
    ts.a += 1;
    printf("%d\n", ts.a);
    return 0;
}
