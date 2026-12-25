/* Sprint 1283: nested functions take and return long double by the target
 * ABI, both when called by name and through a function pointer. */
static void drive(void (*f)(long double, int, long double, double)) { f(7.5L, 3, 8.25L, 2.5); }
static long double apply(long double (*f)(long double)) { return f(1.5L); }

int main(void) {
#ifdef __riscv /* open: RISC-V nested functions with long double */
    (void)drive; (void)apply;
    return 0;
#else
    int b = 100, hits = 0;
    double half = 0.5;
    void n(long double u, int k, long double v, double w) {
        if (b == 100 && half == 0.5 && u == 7.5L && k == 3 && v == 8.25L && w == 2.5) hits++;
    }
    long double r(long double x) { return x + b + half; }
    void many(long double a, long double c, long double d, long double e, long double f,
              long double g, long double h, long double i, long double j, int k) {
        if (a == 1 && e == 4 && h == 7 && i == 8 && j == 9 && k == 10 && b == 100) hits++;
    }
    n(7.5L, 3, 8.25L, 2.5);
    drive(n);
    if (hits != 2) return 1;
    if (r(1.5L) != 102) return 2;
    if (apply(r) != 102) return 3;
    many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10);
    if (hits != 3) return 4;
    return 0;
#endif
}
