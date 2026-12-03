/* _Float16 SysV x86-64 xmm ABI: named args and returns travel as binary16
 * patterns in the low 16 bits of xmm registers (then 8-byte stack slots),
 * unnamed ... args stay half (no promotion to double), and
 * va_arg(ap, _Float16) reads them back. Output is compared against
 * gcc -mavx512fp16. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdarg.h>

static char out_buf[4096];
static int out_len;
#define printf(...) (out_len += snprintf(out_buf + out_len, sizeof(out_buf) - (size_t)out_len, __VA_ARGS__))

static unsigned short bits(_Float16 h) { unsigned short u; memcpy(&u, &h, 2); return u; }

/* 9 named half params: 8 in xmm, 1 on the stack. */
static _Float16 add9(_Float16 a, _Float16 b, _Float16 c, _Float16 d, _Float16 e,
                     _Float16 f, _Float16 g, _Float16 h, _Float16 i) {
    return a+b+c+d+e+f+g+h+i;
}
static _Float16 addh(_Float16 a, _Float16 b) { return a + b; }
static _Float16 passthru(_Float16 x) { return x; }

/* float, half and double share the xmm stream in argument order. */
static double mixf(float a, _Float16 b, double c, _Float16 d) {
    return (double)a + (double)b + c + (double)d;
}

/* unnamed half args: register save area (n <= 8) and overflow (n > 8). */
static double vsumh(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) { _Float16 h = va_arg(ap, _Float16); s += (double)h; }
    va_end(ap);
    return s;
}
/* mixed unnamed double / half / int */
static double vmix(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i += 3) {
        double d = va_arg(ap, double);
        _Float16 h = va_arg(ap, _Float16);
        int k = va_arg(ap, int);
        s += d + (double)h + k;
    }
    va_end(ap);
    return s;
}
/* named half param before the ... */
static double vnamed(_Float16 first, ...) {
    va_list ap; va_start(ap, first);
    double s = (double)first;
    _Float16 h = va_arg(ap, _Float16); s += (double)h;
    double d = va_arg(ap, double); s += d;
    va_end(ap);
    return s;
}
/* nine named halves (the 9th is stack-passed) before the ... */
static double vnamed9(_Float16 a, _Float16 b, _Float16 c, _Float16 d, _Float16 e,
                      _Float16 f, _Float16 g, _Float16 h, _Float16 i, ...) {
    va_list ap; va_start(ap, i);
    double s = (double)i;
    _Float16 x = va_arg(ap, _Float16); s += (double)x;
    va_end(ap);
    return s + (double)(a+b+c+d+e+f+g+h);
}

static const char expected[] =
    "addh 4380\n"
    "pass 3e00\n"
    "add9 51a0\n"
    "fp 4300\n"
    "mixf 15.00\n"
    "vsum3 7.25\n"
    "vsum10 55.00\n"
    "vmix 40.00\n"
    "vnamed 3.50 7.00\n"
    "vnamed9 55.50\n";

int main(void) {
    printf("addh %04x\n", bits(addh(1.5f16, 2.25f16)));
    printf("pass %04x\n", bits(passthru(1.5f16)));
    printf("add9 %04x\n", bits(add9(1.0f16, 2.0f16, 3.0f16, 4.0f16, 5.0f16,
                                    6.0f16, 7.0f16, 8.0f16, 9.0f16)));
    _Float16 (*fp)(_Float16, _Float16) = addh;
    printf("fp %04x\n", bits(fp(3.0f16, 0.5f16)));
    printf("mixf %.2f\n", mixf(1.0f, 2.0f16, 4.0, 8.0f16));
    printf("vsum3 %.2f\n", vsumh(3, 1.5f16, 2.5f16, 3.25f16));
    printf("vsum10 %.2f\n", vsumh(10, 1.0f16, 2.0f16, 3.0f16, 4.0f16, 5.0f16,
                                   6.0f16, 7.0f16, 8.0f16, 9.0f16, 10.0f16));
    printf("vmix %.2f\n", vmix(6, 1.0, 2.0f16, 10, 3.0, 4.0f16, 20));
    printf("vnamed %.2f %.2f\n", vnamed(1.0f16, 2.0f16, 0.5), vnamed(1.5f16, 2.5f16, 3.0));
    printf("vnamed9 %.2f\n", vnamed9(1.0f16, 2.0f16, 3.0f16, 4.0f16, 5.0f16,
                                     6.0f16, 7.0f16, 8.0f16, 9.0f16, 10.5f16));
    int ok = (out_len == (int)strlen(expected)) && memcmp(out_buf, expected, out_len) == 0;
    if (!ok) {
        (void)!write(1, "MISMATCH\nexpected:\n", 19);
        (void)!write(1, expected, strlen(expected));
        (void)!write(1, "got:\n", 5);
        (void)!write(1, out_buf, out_len);
    }
    printf(ok ? "PASS\n" : "FAIL\n");
    (void)!write(1, out_buf + strlen(expected), out_len - strlen(expected));
    return ok ? 0 : 1;
}
