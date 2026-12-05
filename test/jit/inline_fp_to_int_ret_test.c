/* Regression: an inlined (-O2) function with an integer return type must
 * CONVERT a float/double return expression to the integer type. The FP
 * value used to be FMOVed raw into the integer result temp, leaving it
 * unwritten, so the call read garbage (execute/cvt-1: an inlined
 * `long g1(double x) { return (double)(long)x; }` returned 3072). */
static long g1(double x) { return (double)(long)x; }
static int fi(double x) { return x; }
static long fl(float x) { return x; }
static unsigned int fu(double x) { return x; }
static short fs(double x) { return x; }
static long gc(double x) { if (x > 1.0) return (double)(long)x; return 1; }

int main(void) {
    volatile long i = 123456789L;
    volatile double d = 2.75;
    volatile float f = 8.5f;
    if (g1(i) != 123456789L) return 1;
    if (fi(d) != 2) return 2;
    if (fl(f) != 8L) return 3;
    if (fu(d) != 2u) return 4;
    if (fs(d) != 2) return 5;
    if (gc(i) != 123456789L) return 6;
    if (gc(0.5) != 1) return 7;
    return 0;
}
