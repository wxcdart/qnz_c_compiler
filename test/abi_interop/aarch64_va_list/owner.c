#include "cursor.h"

_Static_assert(sizeof(va_list) == 32, "AAPCS64 cursor size");
_Static_assert(_Alignof(va_list) == 8, "AAPCS64 cursor alignment");

static int start(int mode, ...) {
    va_list ap;
    va_start(ap, mode);
    int r = consume(ap, mode);
    va_end(ap);
    return r;
}

static int stacked(long a, long b, long c, long d, long e, long f, long g,
                   long h, long i, double j, double k, double l, double m,
                   double n, double o, double p, double q, double r, ...) {
    if (a + b + c + d + e + f + g + h + i != 45) return 2;
    if (j + k + l + m + n + o + p + q + r != 45) return 3;
    va_list ap;
    va_start(ap, r);
    int code = consume(ap, 83);
    va_end(ap);
    return code;
}

#define VALUES \
    1, 1.5, 2, 2.5, 3, 3.5, 4, 4.5, 5, 5.5, 6, 6.5, 7, 7.5, 8, 8.5, \
    9, 9.5, 10, 10.5, pair, large, hfa, wide

int main(void) {
    Pair pair = {401, 402};
    Large large = {403, 404, 405};
    Hfa hfa = {4.25, 12.5};
    __int128 wide = ((__int128)407 << 64) | 406;
    int rc = start(85, 1, 2, 3, 4, 5, 6, pair, 85);
    if (rc) return rc;
    rc = start(81, wide, 81);
    if (rc) return rc;
    rc = start(84, 1, 2, 3, 4, 5, 6, wide, 84);
    if (rc) return rc;
    rc = start(82, VALUES, 82);
    if (rc) return rc;
    return stacked(1, 2, 3, 4, 5, 6, 7, 8, 9, 1., 2., 3., 4., 5., 6., 7., 8., 9., VALUES, 83);
}
