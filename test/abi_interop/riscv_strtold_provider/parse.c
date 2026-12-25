#include <float.h>
#include <stdlib.h>

_Static_assert(sizeof(long double) == 16 && LDBL_MANT_DIG == 113 &&
               LDBL_MAX_EXP == 16384, "musl scalar long double is binary128");
_Static_assert(_Generic(&strtold, long double (*)(const char *, char **): 1, default: 0),
               "strtold has the ISO signature");

int main(void) {
    char *end = NULL;
    volatile long double value = strtold("0x1.00000000000000000000000008p0;", &end);
    return value != 0x1.00000000000000000000000008p0L || value <= 1.L || !end || *end != ';';
}
