/* The x86-64 late promotion must preserve zero trips, rounding and aliasing. */
__attribute__((noinline)) double fp_accumulator(const double *a, int n, double initial) {
    double accum = initial;
    for (int i = 0; i < n; i++) accum += a[i];
    return accum;
}

__attribute__((noinline)) double fp_accumulator_volatile(const double *a, int n) {
    volatile double accum = 0.0;
    for (int i = 0; i < n; i++) accum += a[i];
    return accum;
}

__attribute__((noinline)) double fp_accumulator_addr(const double *a, int n) {
    double accum = 1.0;
    double *volatile alias = &accum;
    for (int i = 0; i < n; i++) *alias += a[i];
    return accum;
}

int main(void) {
    const double terms[] = {0x1p53, 1.0, -0x1p53, 2.0};
    union { double d; unsigned long long u; } zero;
    zero.d = fp_accumulator(terms, 0, -0.0);
    if (zero.u != 0x8000000000000000ULL) return 1;
    if (fp_accumulator(terms + 1, 1, 2.0) != 3.0) return 2;
    if (fp_accumulator(terms, 4, 0.0) != 2.0) return 3;
    if (fp_accumulator_volatile(terms, 4) != 2.0) return 4;
    if (fp_accumulator_addr(terms + 1, 1) != 2.0) return 5;
    return 0;
}
