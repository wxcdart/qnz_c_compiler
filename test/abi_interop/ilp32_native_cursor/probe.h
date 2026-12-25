#ifndef ZERO_CC_TEST_ILP32_NATIVE_CURSOR_H
#define ZERO_CC_TEST_ILP32_NATIVE_CURSOR_H

#include <stdarg.h>

struct words { int x, y; };

int consume(va_list ap);
int observe(int marker, ...);
int formatted(const char *fmt, ...);
int after_stack(int a, int b, int c, int d, int e, int f, int g, int h, int i, ...);
#ifdef __riscv
int after_complex(double a, double b, double c, double d, double e, double f, double g,
                  _Complex double field, ...);
#endif

#endif
