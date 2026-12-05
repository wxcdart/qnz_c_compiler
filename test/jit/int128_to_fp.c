/* Regression: __int128 -> float/double conversion in every context, not just
 * an explicit cast: initializers, comparison, mixed arithmetic, ternary arms,
 * call arguments and returns. Values are rounded once, to nearest even. */
static double ret_d(__int128 w) { return w; }
static float ret_f(__int128 w) { return w; }
static double arg_d(double x) { return x; }
static float arg_f(float x) { return x; }
struct S { double d; float f; };

int main(void) {
    volatile __int128 W = ((__int128)1 << 70) + 12345;
    volatile __int128 N = -(((__int128)1 << 90) + 777);
    volatile __int128 T2 = ((__int128)1 << 100) + ((__int128)1 << 47) + 1; /* above a double tie */
    volatile __int128 T3 = ((__int128)1 << 100) + ((__int128)1 << 76) + ((__int128)1 << 47); /* above a float tie */
    volatile unsigned __int128 UW = ((unsigned __int128)1 << 127) + 5;
    volatile int k = 1;

    double d = W; if (d != 0x1p+70) return 1;
    d = T2;       if (d != 0x1.0000000000001p+100) return 2;
    float f = T3; if (f != 0x1.000002p+100f) return 3;
    d = UW;       if (d != 0x1p+127) return 4;
    f = N;        if (f != -0x1p+90f) return 5;

    struct S s = { W, N };
    if (s.d != 0x1p+70 || s.f != -0x1p+90f) return 6;
    double arr[2] = { W, N };
    if (arr[0] != 0x1p+70 || arr[1] != -0x1p+90) return 7;
    float farr[2] = { T3, N };
    if (farr[0] != 0x1.000002p+100f || farr[1] != -0x1p+90f) return 8;

    if (!(W < 1e30)) return 9;
    if (!(N > -1e30)) return 10;
    if (W + 1.5 != 0x1p+70) return 11;
    if (2.0f * N != -0x1p+91f) return 12;

    double t = k ? W : 0.5; if (t != 0x1p+70) return 13;
    t = k ? 0.5 : W;        if (t != 0.5) return 14;
    k = 0;
    t = k ? 0.5 : W;        if (t != 0x1p+70) return 15;

    if (arg_d(W) != 0x1p+70) return 16;
    if (arg_f(T3) != 0x1.000002p+100f) return 17;
    if (ret_d(N) != -0x1p+90) return 18;
    if (ret_f(T3) != 0x1.000002p+100f) return 19;
    return 0;
}
