/* Sprint 493: runtime float/complex -> _Bool casts (C99 6.3.1.2).
 * Negative-test battery for the test-46 gap: explicit cast shapes with
 * volatile sources so nothing constant-folds. Covers double, float,
 * _Complex double/float/int, decl-init, assignment, explicit casts in
 * expressions, conditions, argument passing and returns. */
#include <stdio.h>
#include <complex.h>

static int take_bool(_Bool b) { return b; }

static _Bool ret_bool(double x) { return (_Bool)x; }

static volatile _Complex double cz_zero = 0.0 + 0.0i;
static volatile _Complex double cz_re = 0.5 + 0.0i;
static volatile _Complex double cz_im = 0.0 - 0.25i;
static volatile _Complex double cz_wide = 3.5 + 2.0i;
static volatile _Complex float cf_zero = 0.0f + 0.0fi;
static volatile _Complex float cf_im = 0.0f + 3.0fi;
static volatile _Complex int ci_zero = 0 + 0i;
static volatile _Complex int ci_im = 0 + 7i;
static _Bool gb_cx;
static _Bool ret_cx(int which) { if (which) return cz_re; return cz_zero; }
int main(void) {
    volatile double d_pos_frac = 0.5, d_neg_frac = -0.5, d_two = 2.0;
    volatile double d_zero = 0.0, d_neg_zero = -0.0;
    volatile double d_nan = 0.0 / 0.0;
    volatile float f_pos_frac = 0.25f, f_zero = 0.0f;
    unsigned bad = 0;

    /* explicit casts, the shape test 46 missed */
    if ((_Bool)d_pos_frac != 1) bad |= 1;
    if ((_Bool)d_neg_frac != 1) bad |= 2;
    if ((_Bool)d_two != 1) bad |= 4;
    if ((_Bool)d_zero != 0) bad |= 8;
    if ((_Bool)d_neg_zero != 0) bad |= 16;
    if ((_Bool)d_nan != 1) bad |= 32;
    if ((_Bool)f_pos_frac != 1) bad |= 64;
    if ((_Bool)f_zero != 0) bad |= 128;

    /* decl-init and assignment from runtime doubles */
    _Bool b1 = d_pos_frac;
    _Bool b2 = d_zero;
    b1 = d_neg_frac;
    b2 = d_two;
    if (b1 != 1 || b2 != 1) bad |= 256;

    /* conditions and expressions */
    if (!d_pos_frac) bad |= 512;
    if (d_zero) bad |= 1024;
    if (((_Bool)d_pos_frac + (_Bool)d_two) != 2) bad |= 2048;

    /* argument passing and return */
    if (take_bool(d_pos_frac) != 1) bad |= 4096;
    if (take_bool(d_zero) != 0) bad |= 8192;
    if (ret_bool(d_neg_frac) != 1) bad |= 16384;

    /* complex: zero iff real == 0 && imag == 0 */
    if ((_Bool)cz_zero != 0) bad |= 1 << 15;
    if ((_Bool)cz_re != 1) bad |= 1 << 16;
    if ((_Bool)cz_im != 1) bad |= 1 << 17;
    if ((_Bool)cf_zero != 0) bad |= 1 << 18;
    if ((_Bool)cf_im != 1) bad |= 1 << 19;
    if ((_Bool)ci_zero != 0) bad |= 1 << 20;
    if ((_Bool)ci_im != 1) bad |= 1 << 21;

    /* complex in non-cast contexts: assignment (local/global), decl-init,
     * return (inlined at -O2+), and scalar-from-complex real-half stores */
    { _Bool a; a = cz_zero; if (a != 0) bad |= 1 << 22; }
    { _Bool a; a = cz_re; if (a != 1) bad |= 1 << 23; }
    { _Bool a; a = cz_im; if (a != 1) bad |= 1 << 24; }
    { _Bool d = cz_zero; if (d != 0) bad |= 1 << 25; }
    { _Bool d = cz_im; if (d != 1) bad |= 1 << 26; }
    gb_cx = cz_zero; if (gb_cx != 0) bad |= 1 << 27;
    gb_cx = cz_im; if (gb_cx != 1) bad |= 1 << 28;
    if (ret_cx(0) != 0) bad |= 1 << 29;
    if (ret_cx(1) != 1) bad |= 1 << 30;
    /* Keep the real-half scalar stores introduced by Sprint 520 covered. */
    { int y; y = cz_wide; if (y != 3) bad |= 1u << 31; }
    { long z; z = cz_wide; if (z != 3) bad |= 1 << 0; }
    { short sh; sh = cz_wide; if (sh != 3) bad |= 1 << 1; }
    { char ch; ch = cz_wide; if (ch != 3) bad |= 1 << 2; }
    { _Bool arr[2]; arr[0] = cz_zero; arr[1] = cz_im;
      if (arr[0] != 0 || arr[1] != 1) bad |= 1 << 3; }
    /* Non-escaping local: member loads read the scalar-replacement home. */
    { struct { _Bool b; int x; } st;
      st.b = 0; st.b = cz_im; if (st.b != 1) bad |= 1 << 4;
      st.b = cz_zero; if (st.b != 0) bad |= 1 << 4;
      st.x = -7; st.x = cz_wide; if (st.x != 3) bad |= 1 << 4; }
    { _Bool *p; _Bool v; p = &v; *p = cz_zero; if (v != 0) bad |= 1 << 5; }
    { int di = cz_wide; if (di != 3) bad |= 1 << 6; }
    { long dl = cz_wide; if (dl != 3) bad |= 1 << 7; }
    { _Bool db = cz_zero; if (db != 0) bad |= 1 << 8; }
    { _Bool db2 = cz_im; if (db2 != 1) bad |= 1 << 9; }

    /* Use the Sprint 521 layout: the imaginary long-double part is at +16. */
    { volatile long double ld = -0.25L, lz = -0.0L;
      _Complex long double imag = lz + ld * I, zero = lz + lz * I;
      if ((_Bool)ld != 1 || (_Bool)imag != 1 || (_Bool)zero != 0) bad |= 1u << 10; }
    { _Complex double unordered = 0.0 + d_nan * I;
      if ((_Bool)unordered != 1) bad |= 1u << 11; }
    { _Bool bi = ci_im; if (bi != 1) bad |= 1u << 12; }

    printf("%d %d %d %d %d %d %d %d %d %d %d %d %d %d bad=%u\n",
           (int)(_Bool)d_pos_frac, (int)(_Bool)d_neg_frac, (int)(_Bool)d_two,
           (int)(_Bool)d_nan, (int)(_Bool)d_zero, (int)(_Bool)f_pos_frac,
           (int)(_Bool)cz_zero, (int)(_Bool)cz_re, (int)(_Bool)cz_im,
           (int)(_Bool)cf_zero, (int)(_Bool)cf_im,
           (int)(_Bool)ci_zero, (int)(_Bool)ci_im, take_bool(d_pos_frac), bad);
    return bad;
}
