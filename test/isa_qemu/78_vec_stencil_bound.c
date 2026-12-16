/* Sprint 606: stencil negative-offset (a[i-1]+a[i] from i=1) and the
 * i<n-1 bound auto-vectorize. classify_addr_temp refused OP_SUB index
 * arithmetic and the runtime-bound check refused a bound computed in
 * the header (n-1). Expected values are the scalar model on every
 * target at -O0..-O3, including negative/zero/sub-width/tail sizes;
 * in-place stencil keeps sequential semantics (must not chunk). */
#include <stdio.h>

static float a[64], o[64];
static double da[64], do_[64];
static int ia[64], io[64];

__attribute__((noinline)) static void f_neg(void) {
    for (int i = 1; i < 64; i++) o[i] = a[i - 1] + a[i];
}
__attribute__((noinline)) static void f_pos(void) {
    for (int i = 0; i < 63; i++) o[i] = a[i] + a[i + 1];
}
__attribute__((noinline)) static void f_rt_neg(int n) {
    for (int i = 1; i < n; i++) o[i] = a[i - 1] + a[i];
}
__attribute__((noinline)) static void f_rt_pos(int n) {
    for (int i = 0; i < n - 1; i++) o[i] = a[i] + a[i + 1];
}
__attribute__((noinline)) static void f_rt_plain(int n) {
    for (int i = 0; i < n - 1; i++) o[i] = a[i] * 2.0f;
}
__attribute__((noinline)) static void d_rt_neg(int n) {
    for (int i = 1; i < n; i++) do_[i] = da[i - 1] + da[i];
}
__attribute__((noinline)) static void i_rt_pos(int n) {
    for (int i = 0; i < n - 1; i++) io[i] = ia[i] + ia[i + 1];
}
__attribute__((noinline)) static void inplace(void) {
    for (int i = 1; i < 64; i++) a[i] = a[i - 1] + a[i];
}

int main(void) {
    for (int i = 0; i < 64; i++) {
        a[i] = (float)(i - 20) * 0.25f;
        da[i] = (double)(i - 20) * 0.5;
        ia[i] = i * 3 - 50;
    }
    o[0] = -999.0f; f_neg();
    if (o[0] != -999.0f) return 1;
    for (int i = 1; i < 64; i++) if (o[i] != a[i - 1] + a[i]) return 2;
    o[63] = -999.0f; f_pos();
    if (o[63] != -999.0f) return 3;
    for (int i = 0; i < 63; i++) if (o[i] != a[i] + a[i + 1]) return 4;
    int sizes[] = {-3, 0, 1, 2, 3, 4, 5, 9, 17, 63, 64};
    for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; k++) {
        int n = sizes[k];
        for (int i = 0; i < 64; i++) { o[i] = -999.0f; do_[i] = -999.0; io[i] = -999; }
        f_rt_neg(n); d_rt_neg(n);
        for (int i = 0; i < 64; i++) {
            float e = (i >= 1 && i < n) ? a[i - 1] + a[i] : -999.0f;
            double de = (i >= 1 && i < n) ? da[i - 1] + da[i] : -999.0;
            if (o[i] != e) return 5;
            if (do_[i] != de) return 6;
        }
        for (int i = 0; i < 64; i++) { o[i] = -999.0f; io[i] = -999; }
        f_rt_pos(n); i_rt_pos(n);
        for (int i = 0; i < 64; i++) {
            float e = (i < n - 1) ? a[i] + a[i + 1] : -999.0f;
            int ie = (i < n - 1) ? ia[i] + ia[i + 1] : -999;
            if (o[i] != e) return 7;
            if (io[i] != ie) return 8;
        }
        for (int i = 0; i < 64; i++) o[i] = -999.0f;
        f_rt_plain(n);
        for (int i = 0; i < 64; i++)
            if (o[i] != (i < n - 1 ? a[i] * 2.0f : -999.0f)) return 9;
    }
    /* In-place stencil: sequential recurrence, chunking would read
     * stale a[i-1] lanes. */
    for (int i = 0; i < 64; i++) a[i] = 1.0f;
    inplace();
    if (a[63] != 64.0f) return 10;
    printf("vec stencil bound ok\n");
    return 0;
}
