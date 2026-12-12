/* Bitwise compound assignment from a complex operand is a constraint
 * violation (only += -= *= /= are defined for complex); zerocc used to
 * accept it silently and compute with the object's address. */
#include <complex.h>

int main(void)
{
    _Complex double cx = 3.0 + 4.0 * I;
    int i = 1;
    i |= cx;
    return i;
}
