/* va_start must skip named records the way the caller laid them out
 * (Sprint 1315): a 16-byte aligned record on the stack leaves a padding slot. */
#include <stdarg.h>
typedef struct { _Alignas(16) long x[3]; } Big;
typedef struct { _Alignas(32) long x[2]; } Wide;
typedef struct { long double x; } Ld;

#define DECLARE(P)                                                                    \
    long P##_big(long a, long b, long c, long d, long e, long f, long g, Big s, ...); \
    long P##_wide(long a, long b, long c, long d, long e, long f, long g, Wide s, ...); \
    long P##_ld(long a, long b, long c, long d, long e, long f, long g, Ld s, ...);
DECLARE(zc)
DECLARE(gc)
