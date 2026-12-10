/* The raw emitter must zero-extend sized byte/halfword loads. A signed
 * complex part still uses the explicit sign-extension instruction. */
#include <stdio.h>

static _Complex char plain = 200 + 237i;
static _Complex signed char sbyte = 200 + 237i;
static _Complex unsigned char ubyte = 200 + 237i;
static _Complex short shalf = 60000 + 43000i;
static _Complex unsigned short uhalf = 60000 + 43000i;

int main(void) {
    _Complex char local = plain;
    printf("%d %d | %d %d | %d\n", (int)__real__ plain, (int)__imag__ plain,
           (int)__real__ local, (int)__imag__ local, (int)(char)200);
    printf("%d %d | %d %d\n", (int)__real__ sbyte, (int)__imag__ sbyte,
           (int)__real__ ubyte, (int)__imag__ ubyte);
    printf("%d %d | %d %d\n", (int)__real__ shalf, (int)__imag__ shalf,
           (int)__real__ uhalf, (int)__imag__ uhalf);
    return 0;
}
