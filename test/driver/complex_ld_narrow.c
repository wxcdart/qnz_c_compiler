/* `long double _Complex` converts to the narrower complex types everywhere an
 * implicit or explicit conversion happens. */
#define IS(e, r, i) (__real__(e) == (r) && __imag__(e) == (i))

long double _Complex G = 5 + 6.0iL;
static double _Complex take(double _Complex a) { return a; }
static float _Complex takef(float _Complex a) { return a; }
static double _Complex give(long double _Complex a) { return a; }
static float _Complex givef(long double _Complex a) { return a; }

int main(void) {
    long double _Complex a = 3 + 4.0iL, *p = &a;
    double _Complex b = a;
    float _Complex f = a;
    if (!IS(b, 3, 4) || !IS(f, 3, 4)) return 1;
    b = G;
    if (!IS(b, 5, 6)) return 2;
    b = *p;
    f = G;
    if (!IS(b, 3, 4) || !IS(f, 5, 6)) return 3;
    if (!IS(take(a), 3, 4) || !IS(takef(a), 3, 4) || !IS(give(a), 3, 4) || !IS(givef(a), 3, 4)) return 4;
    if (!IS((double _Complex)a, 3, 4) || !IS((float _Complex)a, 3, 4)) return 5;

    double _Complex arr[2] = {a, G};
    struct { double _Complex m; float _Complex n; } s = {a, G};
    if (!IS(arr[0], 3, 4) || !IS(arr[1], 5, 6) || !IS(s.m, 3, 4) || !IS(s.n, 5, 6)) return 6;
    s.m = G;
    arr[1] = a;
    if (!IS(s.m, 5, 6) || !IS(arr[1], 3, 4)) return 7;

    b = 1;
    b += a;
    if (!IS(b, 4, 4)) return 8;
    b = 1;
    b *= a;
    if (!IS(b, 3, 4)) return 9;
    b = a + 1;
    if (!IS(b, 4, 4)) return 10;
    b = 1 ? a : 0;
    if (!IS(b, 3, 4)) return 11;

    _Atomic double _Complex x = 1;
    x = a;
    if (!IS(x, 3, 4)) return 12;
    x += a;
    if (!IS(x, 6, 8)) return 13;
    return 0;
}
