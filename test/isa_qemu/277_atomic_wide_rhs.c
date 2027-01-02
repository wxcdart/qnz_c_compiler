/* Sprint 1613: _Atomic op= with a long double right side used to read the
 * address of the wide value as a number. */
#include <stdio.h>

/* GCC calls this libatomic hook after an inexact atomic FP update. */
void __atomic_feraiseexcept(int excepts) { (void)excepts; }

static _Atomic double ad = 1.5;
static _Atomic float af = 2.5f;
static _Atomic int ai = 7;
static _Atomic unsigned au = 1000u;
static _Atomic short as = 100;
static _Atomic signed char ac = 10;
static _Atomic _Bool ab = 0;
static int calls;

static long double next(void) { calls++; return 2.25L; }

int main(void) {
    volatile long double source = 2.25L;
    long double x = source;
    double member = 0;
    ad += x; af += x; ai += x; au += x; as *= x; ac -= x; ab += x;
    printf("%.6f %.6f %d %u %d %d %d\n", (double)ad, (double)af, (int)ai,
           (unsigned)au, (int)as, (int)ac, (int)ab);
    ad *= next(); af /= next(); ai /= next(); au -= next(); as += next();
    printf("%.6f %.6f %d %u %d %d\n", (double)ad, (double)af, (int)ai,
           (unsigned)au, (int)as, calls);
    member = (ad -= x);
    printf("%.6f %.6f\n", member, (double)ad);
    for (int i = 0; i < 1000; i++) ad += source;
    printf("%.6f\n", (double)ad);
    return 0;
}
