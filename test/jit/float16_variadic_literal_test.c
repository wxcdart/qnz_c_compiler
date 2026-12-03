/* _Float16 variadic LITERAL regression test.
 *
 * Bug: an f16-suffix literal (1.5f16) passed through `...` was marshalled
 * as a DOUBLE by the caller - the literal's semantic type was plain
 * `float`, so the unnamed-argument path in the caller never saw a
 * _Float16 and applied the default argument promotion. va_arg(ap,
 * _Float16) in the callee then read the low 16 bits of a double
 * (usually zero): vs(2, 1.5f16, 2.5f16) printed 0.00 instead of 4.00.
 * Explicit (_Float16) casts and _Float16 variables were unaffected
 * (their types were always right), and named parameters were fine.
 *
 * _Float16 is NOT subject to float->double default argument promotion:
 * literals must travel as _Float16 in the FP register stream, exactly
 * like variables and casts. This test covers bare literals, literals
 * mixed with casts/variables, a named _Float16 parameter before the
 * `...`, literals in a nested call expression, the FP-register
 * overflow area (9th/10th variadic FP argument), and a double variadic
 * argument interleaved with half literals. Expected output matches gcc.
 */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

static char out_buf[2048];
static int out_len;
#define printf(...) (out_len += snprintf(out_buf + out_len, sizeof(out_buf) - (size_t)out_len, __VA_ARGS__))

double vs(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) s += (double)va_arg(ap, _Float16);
    va_end(ap);
    return s;
}

/* Named _Float16 parameter first: it consumes the first FP register,
 * so the variadic stream starts one slot later. */
double named_first(_Float16 first, int n, ...) {
    va_list ap; va_start(ap, n);
    double s = (double)first;
    for (int i = 0; i < n; i++) s += (double)va_arg(ap, _Float16);
    va_end(ap);
    return s;
}

/* Interleaved streams: double, _Float16, double, _Float16. */
double interleaved(int n, ...) {
    va_list ap; va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) {
        s += va_arg(ap, double);
        s += (double)va_arg(ap, _Float16);
    }
    va_end(ap);
    return s;
}

static const char expected[] =
    "lits 4.00\n"
    "mixed 4.25\n"
    "named 4.00\n"
    "nested 8.00\n"
    "overflow 5.00\n"
    "interleaved 7.00\n";

int main(void) {
    _Float16 v = 0.25f16;
    printf("lits %.2f\n", vs(2, 1.5f16, 2.5f16));                    /* the reported case */
    printf("mixed %.2f\n", vs(3, 1.5f16, (_Float16)2.5, v));          /* literal + cast + variable */
    printf("named %.2f\n", named_first(1.0f16, 2, 2.5f16, 0.5f16));   /* named half, then literals */
    printf("nested %.2f\n", vs(2, 1.5f16, 2.5f16) + vs(2, 1.5f16, 2.5f16)); /* nested call exprs */
    printf("overflow %.2f\n", vs(10, 0.5f16, 0.5f16, 0.5f16, 0.5f16, 0.5f16,
                                   0.5f16, 0.5f16, 0.5f16, 0.5f16, 0.5f16)); /* past FP regs */
    printf("interleaved %.2f\n", interleaved(2, 1.0, 1.5f16, 2.0, 2.5f16));
    if (strcmp(out_buf, expected) != 0) {
        fprintf(stderr, "float16_variadic_literal mismatch:\n--- got ---\n%s--- want ---\n%s", out_buf, expected);
        return 1;
    }
    puts("float16_variadic_literal: all ok");
    return 0;
}
