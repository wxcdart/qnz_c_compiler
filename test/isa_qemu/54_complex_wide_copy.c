/* An address-form copy of a 16-byte integer complex must keep both words
 * of each component, and assignment itself must produce a complex value. */
#include <stdio.h>

static _Complex long long src = -10000000000LL + 4886718345iLL;
static _Complex long long g;
static _Complex long long dst[2];
static struct { _Complex long long value; } member;

static void copy_to(_Complex long long *p, _Complex long long *q) {
    *p = *q;
}

int main(void) {
    g = src;
    dst[1] = (dst[0] = g);
    member.value = dst[1];
    copy_to(&g, &member.value);
    printf("%lld %lld\n", (long long)__real__ g, (long long)__imag__ g);
    printf("%lld %lld\n", (long long)__real__ (g = g), (long long)__imag__ dst[1]);
    return 0;
}
