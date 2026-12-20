#define _DEFAULT_SOURCE 1
#define _GNU_SOURCE 1
#include <ctype.h>

static int (*const blank)(int) = isblank;
static int (*const ascii)(int) = isascii;

int main(void) {
    if (!isblank(' ') || !blank('\t') || blank('\n') || isblank('x')) return 1;
    if (!isascii(0) || !ascii(127) || ascii(128) || isascii(255)) return 2;
    return 0;
}
