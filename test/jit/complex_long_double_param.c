/* _Complex long double parameter/return/variadic marshalling. The internal
 * model stores each part as a double in a 16-byte element slot, so the
 * imaginary part lives at +16; caller, callee, return materialization and
 * va_arg must all agree on that layout. Also covers a >16B struct return
 * (hidden sret pointer) with a _Complex double parameter. */
#include <complex.h>
#include <stdarg.h>
#include <stdio.h>

volatile long double vr = 3.0L, vi = 4.0L;

__attribute__((noinline))
static long double use_ld(_Complex long double z)
{
    return creall(z) * 10 + cimagl(z);
}

__attribute__((noinline))
static _Complex long double id_ld(_Complex long double z) { return z; }

__attribute__((noinline))
static long double vsum_ld(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    long double s = 0;
    for (int i = 0; i < n; i++) {
        _Complex long double z = va_arg(ap, _Complex long double);
        s += creall(z) + cimagl(z);
    }
    va_end(ap);
    return s;
}

struct S { double a, b, c; };
__attribute__((noinline))
static struct S mk(_Complex double z)
{
    struct S s = { creal(z), cimag(z), 1 };
    return s;
}

int main(void)
{
    _Complex long double z = vr + vi * I;
    _Complex long double id = id_ld(z);
    struct S s = mk(3.0 + 4.0 * I);
    printf("use=%.1Lf id=%.1Lf%+.1Lfi vld=%.1Lf s=%.1f %.1f %.1f\n",
           use_ld(z), creall(id), cimagl(id), vsum_ld(2, z, z),
           s.a, s.b, s.c);
    /* Explicit cast to scalar takes the real part; external libm call
     * exercises the SysV memory-class argument + ST0:ST1 return. */
    _Complex long double sn = csinl(z);
    printf("cast=%.1f %d sz=%zu csinl=%.4f%+.4fi\n",
           (double)z, (int)z, sizeof(z),
           (double)creall(sn), (double)cimagl(sn));
    return !(use_ld(z) == 34.0L && creall(id) == 3.0L &&
             cimagl(id) == 4.0L && vsum_ld(2, z, z) == 14.0L &&
             s.a == 3.0 && s.b == 4.0 && s.c == 1.0 &&
             (double)z == 3.0 && (int)z == 3 && sizeof(z) == 32);
}
