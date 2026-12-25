#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "probe.h"

int observe(int marker, ...) {
    va_list ap;
    va_start(ap, marker);
    int ok = consume(ap);
    va_end(ap);
    return marker == 13 && ok;
}

int formatted(const char *fmt, ...) {
    va_list ap;
    char *out = NULL;
    va_start(ap, fmt);
    int count = vasprintf(&out, fmt, ap);
    va_end(ap);
    const char expected[] = "13|9|1234567890123|2.5|77";
    int ok = count == (int)(sizeof expected - 1) && out && !strcmp(out, expected);
    free(out);
    return ok;
}

int after_stack(int a, int b, int c, int d, int e, int f, int g, int h, int i, ...) {
    va_list ap;
    va_start(ap, i);
    int ok = consume(ap);
    va_end(ap);
    return a + b + c + d + e + f + g + h + i == 45 && ok;
}

#ifdef __riscv
int after_complex(double a, double b, double c, double d, double e, double f, double g,
                  _Complex double field, ...) {
    va_list ap;
    va_start(ap, field);
    int ok = consume(ap);
    va_end(ap);
    return a + b + c + d + e + f + g == 28.0 && __real__ field == 41.5 &&
           __imag__ field == -7.5 && ok;
}
#endif
