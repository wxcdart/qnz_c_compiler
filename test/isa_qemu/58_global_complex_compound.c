/* A global complex compound assignment must read and update both parts. */
#include <stdio.h>

static _Complex int a = 300 + 400i;
static _Complex int b = 17 - 25i;
static _Complex double d = 3.0 + 4.0i;
static _Complex double e = 2.0 - 1.0i;

int main(void) {
    _Complex int sum = (a += b);
    a -= 10;
    d *= e;
    printf("%d %d | %d %d | %.1f %.1f\n", (int)__real__ sum, (int)__imag__ sum,
           (int)__real__ a, (int)__imag__ a, __real__ d, __imag__ d);
    return 0;
}
