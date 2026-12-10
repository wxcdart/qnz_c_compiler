/* The type-only expression walker must treat the GNU operators as unary
 * and must not evaluate their operand. */
#include <stdio.h>

static _Complex short parts[2];
static _Complex long long wide;
static int calls;

static _Complex double bump(void) {
    ++calls;
    return 2.0 + 1.0i;
}

enum { part_size = sizeof(__real__ parts[0]), part_align = __alignof__(__imag__ parts[0]) };
static char sized[sizeof(__real__ wide)];

int main(void) {
    _Complex float local = 2.0f + 1.0fi;
    printf("%d %d %zu %zu\n", part_size, part_align, sizeof sized, sizeof __imag__ local);
    printf("%zu %zu %zu %zu %d\n", sizeof(__real(parts[calls++])),
           sizeof(__imag__(bump())), sizeof(__real__ parts[0] + 1),
           sizeof((__real__ local, __imag__ wide)), calls);
    return 0;
}
