/* Complex-to-scalar conversion in compound assignment and ternary arms.
 * A complex value is address-form in lowering; these contexts must perform
 * the arithmetic in the complex domain and convert the result (real part,
 * or either-part-nonzero for _Bool), never treat the object address as a
 * scalar. Volatile inputs keep the runtime paths from folding away. */
#include <complex.h>
#include <stdio.h>

volatile double vr = 3.0, vi = 4.0;
volatile int vc = 1;

static double take_double(double d) { return d; }
static double return_complex_as_double(_Complex double z) { return z; }

int main(void)
{
    _Complex double cx = vr + vi * I;
    _Complex double zero = 0.0 + 0.0 * I;
    int i = 10; i += cx;
    int i2 = 10; i2 *= cx;
    double d = 1.5; d += cx;
    double d2 = 10.0; d2 /= cx;
    double d3 = 10.0; d3 -= cx;
    _Bool b = 0; b += cx;
    _Bool bz = 1; bz += zero;

    double td = vc ? cx : 1.0;
    double td0 = !vc ? cx : 1.0;
    int ti = vc ? cx : 2;
    _Bool tb = vc ? cx : 0;
    _Bool tbz = vc ? zero : 1;
    _Complex double tz = vc ? cx : 1.0;
    double init = cx;
    double arg = take_double(cx);
    double ret = return_complex_as_double(cx);
    int generic = _Generic(cx, _Complex double: 7, default: 9);

    /* Sibling conversion contexts. */
    double assign_d = 1.0; assign_d = cx;
    _Bool assign_b = 0; assign_b = 0.0 + vi * I;
    double agg[2] = {cx, 2.0};
    struct Pair { _Complex double z; double d; _Bool b; } pair = {cx, cx, cx};
    struct Bits { int x:5; unsigned y:5; } bits = {1, 1};
    bits.x = cx; bits.y += cx;
    int ia[2] = {10, 20}; int idx = 0; ia[idx++] += cx;
    _Complex double ca[2] = {cx, 1.0}; int j = 0; ca[j++] += cx;

    printf("i=%d i2=%d d=%.2f d2=%.4f d3=%.2f b=%d bz=%d\n",
           i, i2, d, d2, d3, b, bz);
    printf("td=%.1f td0=%.1f ti=%d tb=%d tbz=%d tz=%.1f%+.1fi\n",
           td, td0, ti, tb, tbz, creal(tz), cimag(tz));
    printf("init=%.1f arg=%.1f ret=%.1f generic=%d\n",
           init, arg, ret, generic);
    printf("assign=%.1f %d agg=%.1f pair=%.1f+%.1fi %.1f %d bits=%d %u ia=%d idx=%d ca=%.1f+%.1fi j=%d\n",
           assign_d, assign_b, agg[0], creal(pair.z), cimag(pair.z), pair.d,
           pair.b, bits.x, bits.y, ia[0], idx, creal(ca[0]), cimag(ca[0]), j);
    return !(i == 13 && i2 == 30 && d == 4.5 && d3 == 7.0 && b == 1 &&
             bz == 1 && td == 3.0 && td0 == 1.0 && ti == 3 && tb == 1 &&
             tbz == 0 && creal(tz) == 3.0 && cimag(tz) == 4.0 &&
             init == 3.0 && arg == 3.0 && ret == 3.0 && generic == 7 &&
             assign_d == 3.0 && assign_b == 1 && agg[0] == 3.0 &&
             creal(pair.z) == 3.0 && cimag(pair.z) == 4.0 && pair.d == 3.0 &&
             pair.b == 1 && bits.x == 3 && bits.y == 4 && ia[0] == 13 &&
             idx == 1 && creal(ca[0]) == 6.0 && cimag(ca[0]) == 8.0 && j == 1);
}
