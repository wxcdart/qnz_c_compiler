#include "s45_va_start_record.h"
#define P(n) gc_##n
#define BODY(value)                     \
    va_list ap;                         \
    va_start(ap, s);                    \
    long v = va_arg(ap, long);          \
    long w = va_arg(ap, long);          \
    va_end(ap);                         \
    return v * 100 + w + a + g * 10000 + (long)(value) * 1000
long P(big)(long a, long b, long c, long d, long e, long f, long g, Big s, ...) { BODY(s.x[2]); }
long P(wide)(long a, long b, long c, long d, long e, long f, long g, Wide s, ...) { BODY(s.x[1]); }
long P(ld)(long a, long b, long c, long d, long e, long f, long g, Ld s, ...) { BODY(s.x); }
