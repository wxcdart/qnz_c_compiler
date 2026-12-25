/* AAPCS64 C.13: a two-word record never straddles x7 and the stack. */
#include <stdarg.h>
typedef struct { long a, b; } LL;
typedef struct { double a, b; } DD;
typedef struct { __attribute__((aligned(16))) long a; long b; } A16;
typedef struct { long a, b; } __attribute__((aligned(16))) TA;

long split_named(long a, long b, long c, long d, long e, long f, long g, LL s, long z)
{
    return a + b + c + d + e + f + g * 10000 + s.a * 1000 + s.b * 100 + z;
}

/* A two-double record uses the FP bank, so z still takes x7. */
long split_hfa(long a, long b, long c, long d, long e, long f, long g, DD s, long z)
{
    return a + b + c + d + e + f + g * 10000 + (long)s.a * 1000 + (long)s.b * 100 + z;
}

/* __int128 follows the same rule, for named and variadic callees. */
long split_i128(long a, long b, long c, long d, long e, long f, long g, __int128 v, long z)
{
    return a + b + c + d + e + f + g * 10000 + (long)v * 100 + z;
}

long split_i128_va(long a, long b, long c, long d, long e, long f, long g, __int128 v, ...)
{
    va_list ap;
    va_start(ap, v);
    long z = va_arg(ap, long);
    va_end(ap);
    return a + b + c + d + e + f + g * 10000 + (long)v * 100 + z;
}

long split_va(long a, long b, long c, long d, long e, long f, long g, LL s, ...)
{
    va_list ap;
    va_start(ap, s);
    long z = va_arg(ap, long);
    LL t = va_arg(ap, LL);
    va_end(ap);
    return a + b + c + d + e + f + g * 10000 + s.a * 1000 + s.b * 100 + z + t.a * 7 + t.b;
}

/* C.10: a member aligned to 16 rounds the register number or the stack slot
 * up; the same attribute on the record type (TA) does not. */
long even_reg(long p, A16 s, long z) { return p * 10000 + (s.a * 10 + s.b) * 100 + z; }
long even_i128(long p, __int128 v, long z) { return p * 10000 + (long)v * 100 + z; }
long even_stack(long a, long b, long c, long d, long e, long f, long g, long h, long p, A16 s, long z)
{
    return a + b + c + d + e + f + g + h + p * 10000 + (s.a * 10 + s.b) * 100 + z;
}
long plain_reg(long p, TA s, long z) { return p * 10000 + (s.a * 10 + s.b) * 100 + z; }

long even_va(long p, ...)
{
    va_list ap;
    va_start(ap, p);
    A16 s = va_arg(ap, A16);
    long y = va_arg(ap, long);
    TA t = va_arg(ap, TA);
    long z = va_arg(ap, long);
    va_end(ap);
    return p * 10000 + (s.a * 10 + s.b) * 100 + (t.a * 10 + t.b) * 3 + y * 7 + z;
}

long even_after_named(long p, A16 s, ...)
{
    va_list ap;
    va_start(ap, s);
    long z = va_arg(ap, long);
    va_end(ap);
    return p * 10000 + (s.a * 10 + s.b) * 100 + z;
}
