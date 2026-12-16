/* Sprint 603: single-load loops (copy, scale, add-constant, int scale)
 * auto-vectorize; the load_count < 2 guard refused them on every target
 * even though the transform is per-load generic and Sprint 601 splats
 * cover the constant operand on fixed-width targets. Expected values
 * are the scalar model on every target at -O0..-O3, including runtime
 * bounds with negative/zero/sub-width/tail trip counts. */
#include <stdio.h>

static float a[64], o[64];
static double da[64], do_[64];
static int ia[64], io[64];

__attribute__((noinline)) static void f_copy(void) {
    for (int i = 0; i < 64; i++) o[i] = a[i];
}
__attribute__((noinline)) static void f_scale(void) {
    for (int i = 0; i < 64; i++) o[i] = a[i] * 2.0f;
}
__attribute__((noinline)) static void f_add_const(void) {
    for (int i = 0; i < 64; i++) o[i] = a[i] + 1.0f;
}
__attribute__((noinline)) static void f_rt_scale(int n) {
    for (int i = 0; i < n; i++) o[i] = a[i] * 2.0f;
}
__attribute__((noinline)) static void f_rt_copy(int n) {
    for (int i = 0; i < n; i++) o[i] = a[i];
}
__attribute__((noinline)) static void d_scale(void) {
    for (int i = 0; i < 64; i++) do_[i] = da[i] * 0.5;
}
__attribute__((noinline)) static void i_scale(void) {
    for (int i = 0; i < 64; i++) io[i] = ia[i] * 3;
}
__attribute__((noinline)) static void i_rt_add(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] + 7;
}

__attribute__((noinline)) static void p_copy(float *dst, const float *src, int n) {
    for (int i = 0; i < n; i++) dst[i] = src[i];
}
__attribute__((noinline)) static void shifted_scale(void) {
    for (int i = 0; i < 63; i++) a[i + 1] = a[i] * 2.0f;
}

int main(void) {
    for (int i = 0; i < 64; i++) {
        a[i] = (float)(i - 20) * 0.25f;
        da[i] = (double)(i - 20) * 0.5;
        ia[i] = i * 3 - 50;
    }
    f_copy();
    for (int i = 0; i < 64; i++) if (o[i] != a[i]) return 1;
    f_scale();
    for (int i = 0; i < 64; i++) if (o[i] != a[i] * 2.0f) return 2;
    f_add_const();
    for (int i = 0; i < 64; i++) if (o[i] != a[i] + 1.0f) return 3;
    d_scale();
    for (int i = 0; i < 64; i++) if (do_[i] != da[i] * 0.5) return 4;
    i_scale();
    for (int i = 0; i < 64; i++) if (io[i] != ia[i] * 3) return 5;
    int sizes[] = {-3, 0, 1, 3, 4, 5, 9, 17, 63, 64};
    for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; k++) {
        int n = sizes[k], e = n < 0 ? 0 : n;
        for (int i = 0; i < 64; i++) { o[i] = -999.0f; io[i] = -999; }
        f_rt_scale(n); i_rt_add(n);
        for (int i = 0; i < 64; i++) {
            if (o[i] != (i < e ? a[i] * 2.0f : -999.0f)) return 6;
            if (io[i] != (i < e ? ia[i] + 7 : -999)) return 7;
        }
        for (int i = 0; i < 64; i++) o[i] = -999.0f;
        f_rt_copy(n);
        for (int i = 0; i < 64; i++)
            if (o[i] != (i < e ? a[i] : -999.0f)) return 8;
    }
    /* Overlapping forward copy/scale keep sequential semantics: the
     * vectorizer must not chunk these (61/62 idiom shapes). */
    for (int i = 0; i < 64; i++) o[i] = (float)i;
    o[0] = 43.0f;
    p_copy(o + 1, o, 63);
    for (int i = 0; i < 64; i++) if (o[i] != 43.0f) return 9;
    for (int i = 0; i < 64; i++) a[i] = 1.0f;
    shifted_scale();
    if (a[63] != 9223372036854775808.0f) return 10; /* 2^63 */
    printf("vec single load ok\n");
    return 0;
}
