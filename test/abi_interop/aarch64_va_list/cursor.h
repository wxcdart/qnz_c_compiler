#ifndef AARCH64_VA_LIST_CURSOR_TEST_H
#define AARCH64_VA_LIST_CURSOR_TEST_H
#include <stdarg.h>

typedef struct { long x, y; } Pair;
typedef struct { long x, y, z; } Large;
typedef struct { double x, y; } Hfa;
int consume(va_list ap, int mode);
#endif
