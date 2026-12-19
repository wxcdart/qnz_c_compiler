#include <stdio.h>
#include <stddef.h>

/* Sprint 778 (Lua ldump.c): the unevaluated type walker did not decay
 * an array operand of '+'/'-' to a pointer, so sizeof (b + 1) typed
 * as int (4) and sizeof ((b + 1)[0]) left the subscript unconsumed.
 * Assignment and call postfixes after a parenthesized operand had the
 * same unconsumed-suffix failure. */
static double dbl_of(int x) { return x; }

int main(void) {
    unsigned char b[16];
    unsigned char *p = b;
    size_t a = sizeof (b + 1);
    size_t c = sizeof (1 + b);
    size_t d = sizeof ((b + 1)[0]);
    size_t e = sizeof ((p = b)[0]);
    size_t f = sizeof ((dbl_of)(3));
    size_t g = _Alignof ((b + 1)[0]);

    if (a != sizeof (void *) || c != sizeof (void *) || d != 1 ||
        e != 1 || f != sizeof (double) || g != 1) {
        fprintf(stderr, "FAIL: a=%zu c=%zu d=%zu e=%zu f=%zu g=%zu\n",
                a, c, d, e, f, g);
        return 1;
    }
    printf("PASS: sizeof_paren_array_decay_subscript\n");
    return 0;
}
