/* _Float16 x86-64 System V ABI (gcc-compatible): arguments and returns
 * travel in XMM registers (binary16 bits in the low 16 bits), sharing the
 * SSE stream with float/double - NOT in a GPR. Exercises named args mixed
 * with int/double in different orders, a _Float16 return, the SSE stack
 * overflow (9th FP arg), a half after 6 GPRs, an indirect call, and
 * variadic va_arg(_Float16) incl. the overflow area. Values are only
 * passed/returned and widened to double (F16C) for printing, so the test
 * runs on hosts without AVX512-FP16. Expected output matches gcc. */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

static char out_buf[2048];
static int out_len;
#define printf(...) (out_len += snprintf(out_buf + out_len, sizeof(out_buf) - (size_t)out_len, __VA_ARGS__))

static unsigned short bits(_Float16 h) { unsigned short u; memcpy(&u, &h, 2); return u; }

_Float16 pick2(int i, _Float16 a, double d, _Float16 b) { (void)i; (void)d; return b; }
_Float16 idh(_Float16 a) { return a; }
double widen2(_Float16 a, _Float16 b) { return (double)a + (double)b; }
_Float16 ninth(double a, double b, double c, double d, double e, double f, double g, double h, _Float16 i) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; return i;
}
_Float16 after6gp(int a, int b, int c, int d, int e, int f, _Float16 h) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; return h;
}
double vsum(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) s += (double)va_arg(ap, _Float16);
    va_end(ap);
    return s;
}

static const char expected[] =
    "pick2 4080\n"
    "idh 3e00\n"
    "widen2 3.75\n"
    "ninth c300\n"
    "after6gp 3400\n"
    "indirect 4000\n"
    "vsum 4.25\n"
    "vsum10 55\n"
    "vlit 4 3 2\n";

int main(void) {
    _Float16 x = 1.5f, y = 2.25f;
    printf("pick2 %04x\n", bits(pick2(7, x, 3.5, y)));
    printf("idh %04x\n", bits(idh(x)));
    printf("widen2 %g\n", widen2(x, y));
    printf("ninth %04x\n", bits(ninth(1, 2, 3, 4, 5, 6, 7, 8, (_Float16)-3.5f)));
    printf("after6gp %04x\n", bits(after6gp(1, 2, 3, 4, 5, 6, (_Float16)0.25f)));
    _Float16 (*fp)(_Float16) = idh;
    printf("indirect %04x\n", bits(fp((_Float16)2.0f)));
    printf("vsum %g\n", vsum(3, x, y, (_Float16)0.5f));
    printf("vsum10 %g\n", vsum(10, (_Float16)1.0f, (_Float16)2.0f, (_Float16)3.0f, (_Float16)4.0f, (_Float16)5.0f,
                              (_Float16)6.0f, (_Float16)7.0f, (_Float16)8.0f, (_Float16)9.0f, (_Float16)10.0f));
    printf("vlit %g %g %d\n", vsum(2, 1.5f16, 2.5f16), vsum(3, 1.5f16, -0.5f16, 2.0f16), (int)sizeof(1.5f16));
#undef printf
    if (strcmp(out_buf, expected) != 0) {
        fputs("MISMATCH\n--- got ---\n", stdout); fputs(out_buf, stdout);
        fputs("--- expected ---\n", stdout); fputs(expected, stdout);
        return 1;
    }
    puts("float16_abi: OK");
    return 0;
}
