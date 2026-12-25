#include <float.h>
#include <stdlib.h>

#if defined(__riscv)
#include <stdarg.h>

#define Q 0x1.00000000000000000000000008p0L
#define SUM 0x1.80000000000000000000000004p1L
#define SEVEN int a, int b, int c, int d, int e, int f, int g
#define NINE SEVEN, int h, int i

_Static_assert(sizeof(long double) == 16 && LDBL_MANT_DIG == 113 &&
               LDBL_MAX_EXP == 16384, "RISC-V Linux scalar long double is binary128");
_Static_assert(_Generic(&strtold, long double (*)(const char *, char **): 1, default: 0),
               "strtold has the ISO signature");

static volatile long double initial = (1.L + 0x1p-101L);
static volatile long double near_one;
static volatile long double tiny = 0x1p-16494L;
static volatile double d = -1.25;
static volatile float f = 1.5f;
static volatile long long i = -0x20000000000003LL;
static volatile unsigned long long u = 0x8000000000000003ULL;

static __attribute__((noinline)) long double split(SEVEN, long double value, int tail) {
    return a + b + c + d + e + f + g == 28 && tail == 77 ? value + 2.L : -1.L;
}

static __attribute__((noinline)) long double stacked(NINE, long double value, int tail) {
    return a + b + c + d + e + f + g + h + i == 45 && tail == 99 ? value : -1.L;
}

static __attribute__((noinline)) int reg_args(int tag, ...) {
    va_list ap;
    va_start(ap, tag);
    long double value = va_arg(ap, long double);
    int tail = va_arg(ap, int);
    va_end(ap);
    return tag == 17 && value == Q && tail == 22;
}

static __attribute__((noinline)) int stack_args(SEVEN, long double named, int last, ...) {
    va_list ap;
    va_start(ap, last);
    long double value = va_arg(ap, long double);
    int tail = va_arg(ap, int);
    va_end(ap);
    return a + b + c + d + e + f + g == 28 && named == SUM && last == 42 &&
           value == Q && tail == 32;
}

static __attribute__((noinline)) _Complex long double complex_from_scalar(long double value) {
    return value;
}

static _Complex long double aliased_global = 0x1.00000000000000000000000008p0L
                                             - 0x1.80000000000000000000000004p1iL;

static __attribute__((noinline)) long double get_part(const long double *p) { return *p; }
static __attribute__((noinline)) void put_part(long double *p, long double value) { *p = value; }

static __attribute__((noinline)) _Complex long double roundtrip(_Complex long double value, int tag) {
    if (tag != 93) __real__ value = 0.L;
    return value;
}

static int part_pointer(void) {
    if (get_part(&__real__ aliased_global) != Q || get_part(&__imag__ aliased_global) != -SUM)
        return 0;
    _Complex long double values[2];
    values[0] = aliased_global;
    values[1] = roundtrip(values[0], 93);
    if (__real__ values[1] != Q || __imag__ values[1] != -SUM) return 0;
    put_part(&__real__ values[1], -Q);
    put_part(&__imag__ values[1], SUM);
    if (__real__ values[1] != -Q || __imag__ values[1] != SUM ||
        __real__ values[0] != Q || __imag__ values[0] != -SUM) return 0;
    __real__ values[1] = Q;
    return get_part(&__real__ values[1]) == Q;
}

int main(void) {
    char *end = NULL;
    near_one = strtold("0x1.00000000000000000000000008p0;", &end);
    if (near_one != Q || !end || *end != ';' || near_one <= 1.L || initial != Q) return 1;
    if (split(1, 2, 3, 4, 5, 6, 7, near_one, 77) != SUM) return 2;
    if (stacked(1, 2, 3, 4, 5, 6, 7, 8, 9, near_one, 99) != Q) return 3;
    int (*volatile indirect)(int, ...) = reg_args;
    if (!indirect(17, near_one, 22)) return 4;
    if (!stack_args(1, 2, 3, 4, 5, 6, 7, SUM, 42, near_one, 32)) return 5;
    volatile long double di = d, fi = f, si = i, ui = u;
    if (di != -1.25L || fi != 1.5L || (double)di != d || (float)fi != f) return 6;
    if (si != -0x20000000000003p0L || ui != 0x8000000000000003p0L ||
        (long long)si != i || (unsigned long long)ui != u) return 7;
    if (!tiny || !__builtin_isfinite(tiny) || __builtin_isnormal(tiny)) return 8;
    volatile _Complex long double bridged = 1.25L;
    if (__real__ bridged != 1.25L || __imag__ bridged != 0.L || (long double)bridged != 1.25L) return 9;
    struct { long double values[2]; } local = { .values = { Q, SUM } };
    if (local.values[0] != Q || local.values[1] != SUM) return 10;
    long double old = local.values[0]++;
    long double next = --local.values[1];
    if (old != Q || local.values[0] != Q + 1.L || next != SUM - 1.L ||
        local.values[1] != next) return 11;
    bridged = complex_from_scalar(9.5L);
    long double part = (__imag__ bridged = -4.25L);
    if (part != -4.25L || __real__ bridged != 9.5L || __imag__ bridged != part ||
        __imag__ complex_from_scalar(9.5L) != 0.L) return 12;
    if (!part_pointer()) return 13;
    return 0;
}
#else
int main(void) { return 0; }
#endif
