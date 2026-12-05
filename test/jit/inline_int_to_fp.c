/* Regression: an inlined (-O2) function must convert integer values to
 * float/double at its argument and return boundaries. An inlined
 * `static double f(int x) { return x; }` returned the raw integer bits as the
 * FP result, and an __int128 or u64 argument to a double parameter was
 * converted as a signed 64-bit value. */
static double ri(int x) { return x; }
static double rl(long x) { return x; }
static float ru(unsigned long x) { return x; }
static double rw(__int128 x) { return x; }
static float rwf(unsigned __int128 x) { return x; }
static double ad(double x) { return x; }
static float af(float x) { return x; }
static int back(double x) { return (int)x; }

int main(void) {
    volatile int a = 5; volatile long b = 7; volatile unsigned long u = ~0UL;
    volatile __int128 w = ((__int128)1 << 70) + 12345;
    volatile unsigned __int128 uw = ((unsigned __int128)1 << 100) + (((unsigned __int128)1 << 76) | ((unsigned __int128)1 << 47));
    if (ri(a) != 5.0) return 1;
    if (rl(b) != 7.0) return 2;
    if (ru(u) != 0x1p+64f) return 3;
    if (rw(w) != 0x1p+70) return 4;
    if (rwf(uw) != 0x1.000002p+100f) return 5;
    if (ad(u) != 0x1p+64) return 6;
    if (ad(w) != 0x1p+70) return 7;
    if (af(u) != 0x1p+64f) return 8;
    if (back(2.75) != 2) return 9;
    return 0;
}
