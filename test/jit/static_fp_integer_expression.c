/* A floating destination does not convert the operands of an integer ICE. */
enum { SHIFT = 6, COUNT = 7 };
static const struct { double min, max; } limits = { 1 << 0, (1 << SHIFT) - 1 };
static double d = 3 / 2, negative = -3 / 2, fp = 3.0 / 2;
static float a[] = { -7 % 3, 1 << 2 + 1, (12 >> 1) ^ (7 & 3), ~1,
                     0 || (!0 && 4 > 3), 1 ? COUNT - 1 : 0, -(1 / 2) };
static double mixed = 0.5 + (3 / 2), inf = 1.0 / 0.0, nz = -0.0;

int main(void) {
    static double local = 1 << (1 ? 3 : 0);
    if (local != 8.0) return 6;
    if (limits.min != 1.0 || limits.max != 63.0) return 1;
    if (d != 1.0 || negative != -1.0 || fp != 1.5 || mixed != 1.5) return 2;
    if (a[0] != -1.0f || a[1] != 8.0f || a[2] != 5.0f || a[3] != -2.0f) return 3;
    if (a[4] != 1.0f || a[5] != 6.0f || __builtin_signbit(a[6])) return 4;
    if (!__builtin_isinf(inf) || !__builtin_signbit(nz)) return 5;
    return 0;
}
