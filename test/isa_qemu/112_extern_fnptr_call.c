/* Sprint 740: calling through an extern function-pointer variable
 * segfaulted on all targets. The extern object declaration registers
 * in the function table (is_object), and call lowering treated it as
 * a direct callee, emitting a call to the variable's address. */
#include <stdio.h>

static double add(double a, double b) { return a + b; }
extern double (*fp)(double, double);
double (*fp)(double, double) = add;
extern int x;
int x = 42;

int main(void) {
    printf("%g %d\n", fp(1.5, 2.5), x);
    return 0;
}
