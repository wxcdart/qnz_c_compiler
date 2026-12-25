/* Sprint 1217: check the exposed type without requiring a libc provider. */
#define _GNU_SOURCE 1
#include <stdlib.h>

_Static_assert(_Generic(&setkey, void (*)(const char *): 1, default: 0), "setkey signature");

int main(void) { return 0; }
