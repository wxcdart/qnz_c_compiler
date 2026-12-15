/* Sprint 575: after eight double register arguments, preserve both XLEN
 * words of each named double. Exercise register, split and stack placement
 * on RV32, and aligned stack placement interleaved with integers on ARM. */
#define FP8 double a, double b, double c, double d, double e, double f, double g, double h
#define FP8_OK (a == 1 && b == 2 && c == 3 && d == 4 && e == 5 && f == 6 && g == 7 && h == 8)
#define FP8_ARGS 1, 2, 3, 4, 5, 6, 7, 8
#define NINTH 0x1.23456789abcdep+3
#define TENTH 0x1.987654321abcdp+3

static __attribute__((noinline)) int ninth(FP8, double i, double j) {
    return FP8_OK && i == NINTH && j == TENTH;
}

static __attribute__((noinline)) int split(int p, int q, int r, int s, int t, int u, int v,
                                           FP8, double i, int tail) {
    return p == 11 && q == 12 && r == 13 && s == 14 && t == 15 && u == 16 && v == 17 &&
           FP8_OK && i == NINTH && tail == 99;
}

static __attribute__((noinline)) int mixed(FP8, double i, int p, int q, int r, int s, int t,
                                           int u, int v, int w, int x, double j) {
    return FP8_OK && i == NINTH && p == 11 && q == 12 && r == 13 && s == 14 && t == 15 &&
           u == 16 && v == 17 && w == 18 && x == 19 && j == TENTH;
}

int main(void) {
    volatile double i = NINTH, j = TENTH;
    if (!ninth(FP8_ARGS, i, j)) return 1;
    if (!split(11, 12, 13, 14, 15, 16, 17, FP8_ARGS, i, 99)) return 2;
    if (!mixed(FP8_ARGS, i, 11, 12, 13, 14, 15, 16, 17, 18, 19, j)) return 3;
    return 0;
}
