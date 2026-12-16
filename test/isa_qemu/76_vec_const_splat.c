/* Sprint 601: in-body constant splats vectorize on every fixed-width
 * SIMD target, not just x86-64 (NEON, AArch32 VFP/NEON, RISC-V without
 * RVV included; scalable SVE/RVV loops still refuse splats). Expected
 * values are the scalar model on every target at -O0..-O3. */
#include <stdio.h>

static float a[64], b[64], o[64];
static double da[64], db[64], do_[64];
static int ia[64], ib[64], io[64];

__attribute__((noinline)) static void f_const(void) {
    for (int i = 0; i < 64; i++) o[i] = a[i] + b[i] * 2.0f;
}
__attribute__((noinline)) static void f_two_consts(void) {
    for (int i = 0; i < 64; i++) o[i] = a[i] * 3.0f - b[i] * 0.5f + 1.25f;
}
__attribute__((noinline)) static void f_rt_const(int n) {
    for (int i = 0; i < n; i++) o[i] = a[i] * 2.0f + b[i];
}
__attribute__((noinline)) static void d_const(void) {
    for (int i = 0; i < 64; i++) do_[i] = da[i] + db[i] * 2.0;
}
__attribute__((noinline)) static void i_const(void) {
    for (int i = 0; i < 64; i++) io[i] = ia[i] + ib[i] * 7 - 3;
}
__attribute__((noinline)) static void i_rt_const(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] * 5 + ib[i];
}

int main(void) {
    for (int i = 0; i < 64; i++) {
        a[i] = (float)(i - 20); b[i] = (float)(i % 7 - 3);
        da[i] = (double)(i - 20) * 0.5; db[i] = (double)(i % 7 - 3);
        ia[i] = i * 3 - 50; ib[i] = i % 11 - 5;
    }
    f_const();
    for (int i = 0; i < 64; i++) if (o[i] != a[i] + b[i] * 2.0f) return 1;
    f_two_consts();
    for (int i = 0; i < 64; i++)
        if (o[i] != a[i] * 3.0f - b[i] * 0.5f + 1.25f) return 2;
    d_const();
    for (int i = 0; i < 64; i++) if (do_[i] != da[i] + db[i] * 2.0) return 3;
    i_const();
    for (int i = 0; i < 64; i++) if (io[i] != ia[i] + ib[i] * 7 - 3) return 4;
    int sizes[] = {-3, 0, 1, 3, 4, 5, 9, 17, 63, 64};
    for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; k++) {
        int n = sizes[k], e = n < 0 ? 0 : n;
        for (int i = 0; i < 64; i++) { o[i] = -999.0f; io[i] = -999; }
        f_rt_const(n); i_rt_const(n);
        for (int i = 0; i < 64; i++) {
            if (o[i] != (i < e ? a[i] * 2.0f + b[i] : -999.0f)) return 5;
            if (io[i] != (i < e ? ia[i] * 5 + ib[i] : -999)) return 6;
        }
    }
    printf("vec const splat ok\n");
    return 0;
}
