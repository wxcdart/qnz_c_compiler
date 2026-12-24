#include "values.h"

#if defined(FORWARD)
int consume(va_list ap, int kind);
#else
#define consume(ap, kind) read_args(ap, kind)
#endif

#ifndef PART
#define PART 0
#endif

__attribute__((noinline)) static int cross_gp(int mark, ...)
{
    va_list ap;
    va_start(ap, mark);
    int status = consume(ap, 0);
    va_end(ap);
    return status;
}

__attribute__((noinline)) static int reg_hole(int mark, ...)
{
    va_list ap;
    va_start(ap, mark);
    int status = consume(ap, PART == 5 ? 4 : 1);
    va_end(ap);
    return status;
}

__attribute__((noinline)) static int last_gp(int a, int b, int c, int d, int e, int f, int mark, ...)
{
    if (a + b + c + d + e + f + mark != 28) return 61;
    va_list ap;
    va_start(ap, mark);
    int status = consume(ap, PART == 2 ? 2 : 1);
    va_end(ap);
    return status;
}

__attribute__((noinline)) static void use_local(volatile char *x)
{
    *x = 11;
}

__attribute__((noinline)) static int named_stack(int a, int b, int c, int d, int e, int f, int g, int h, int mark, ...)
{
#if PART == 6
    volatile char local[4096];
    use_local(local);
    if (local[0] != 11) return 62;
#endif
    if (a + b + c + d + e + f + g + h + mark != 45) return 63;
    va_list ap;
    va_start(ap, mark);
    int status = consume(ap, PART == 4 ? 1 : 3);
    va_end(ap);
    return status;
}

__attribute__((noinline)) static int named_fp(double a, double b, double c,
                                            double d, double e, double f,
                                            double g, double h, double i, int mark, ...)
{
    if (a + b + c + d + e + f + g + h + i != 45.0 || mark != 91) return 64;
    va_list ap;
    va_start(ap, mark);
    int status = consume(ap, 0);
    va_end(ap);
    return status;
}

__attribute__((noinline)) static struct big with_sret(int mark, ...)
{
    va_list ap;
    va_start(ap, mark);
    int status = consume(ap, 0);
    va_end(ap);
    return (struct big){mark, status, 88};
}

int main(void)
{
    if (PART == 0) return cross_gp(1, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 7.25);
    if (PART == 1) return reg_hole(1, WIDE_VALUE, 321);
    if (PART == 2) return last_gp(1, 2, 3, 4, 5, 6, 7, (struct pair){13, 29}, (struct big){99, 998, 997}, 321);
    if (PART == 3) return last_gp(1, 2, 3, 4, 5, 6, 7, WIDE_VALUE, 321);
    if (PART == 4) return named_stack(1, 2, 3, 4, 5, 6, 7, 8, 9, WIDE_VALUE, 321);
    if (PART == 5) return reg_hole(1, (struct aligned_pair){27, 39}, 321);
    if (PART == 6) return named_stack(1, 2, 3, 4, 5, 6, 7, 8, 9, 321, WIDE_VALUE, 654);
    if (PART == 7) return named_fp(1, 2, 3, 4, 5, 6, 7, 8, 9, 91,
                                   101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 7.25);
    struct big got = with_sret(301, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 7.25);
    if (got.a != 301 || got.c != 88) return 65;
    return (int)got.b;
}
