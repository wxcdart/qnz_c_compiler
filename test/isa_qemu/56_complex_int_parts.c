/* Reading a signed integer part of a complex value sign-extends from the
 * part's own width, not from a byte. */
#include <stdio.h>

static _Complex int gi = 300 + 70000i;
static _Complex short gs = 300 - 20000i;

int main(void) {
    _Complex int li = gi;
    printf("%d %d\n", (int)__real__ gi, (int)__imag__ gi);
    printf("%d %d\n", (int)__real__ li, (int)__imag__ li);
    printf("%d %d\n", (int)__real__ gs, (int)__imag__ gs);
    _Complex int neg = -300 - 70000i;
    printf("%d %d\n", (int)__real__ neg, (int)__imag__ neg);
    return 0;
}
