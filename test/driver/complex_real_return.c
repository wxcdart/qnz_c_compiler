/* A real value returned from a floating complex function is {value, 0}. */
static long double ld = 6;
static int n = 5;
static char ch = 9;
static float fl = 2.5f;
static unsigned long long big = 7;

static double _Complex d_const(void) { return 3; }
static double _Complex d_frac(void) { return 3.5; }
static double _Complex d_int(void) { return n + 1; }
static double _Complex d_char(void) { return ch; }
static double _Complex d_float(void) { return fl; }
static double _Complex d_big(void) { return big; }
static double _Complex d_ld(void) { return ld; }
static float _Complex f_const(void) { return 3; }
static float _Complex f_float(void) { return fl; }
static float _Complex f_ld(void) { return ld; }
static long double _Complex l_int(void) { return n; }
__attribute__((noinline)) double _Complex d_param(int v) { return v; }

#define IS(e, v) (__real__(e) == (v) && __imag__(e) == 0)

int main(void) {
    if (!IS(d_const(), 3) || !IS(d_frac(), 3.5) || !IS(d_int(), 6)) return 1;
    if (!IS(d_char(), 9) || !IS(d_float(), 2.5) || !IS(d_big(), 7) || !IS(d_ld(), 6)) return 2;
    if (!IS(f_const(), 3) || !IS(f_float(), 2.5f) || !IS(f_ld(), 6)) return 3;
    if (!IS(l_int(), 5) || !IS(d_param(8), 8)) return 4;
    return 0;
}
