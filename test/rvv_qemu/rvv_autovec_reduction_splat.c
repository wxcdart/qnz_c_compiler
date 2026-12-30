/* Sprint 1418: runtime-bound scalable reductions (int/float/double,
 * dot product) and FP runtime-scalar splats (saxpy/daxpy/fill).
 * Before: the scalable runtime-bound branch never ran reduction
 * detection and FP runtime scalars refused, so all of these stayed
 * scalar under -mrvv while fixed-trip/int twins vectorized. The
 * exit hadd also reduced only the ambient tail vl, dropping upper
 * accumulator lanes at VLEN > 128 (fixed-trip 65-element case). */
#include <stdint.h>
#include <stdio.h>

static int32_t ia[4096];
static float fa[4096], fb[4096], fo[4096];
static double da[4096], db[4096], dout[4096];

__attribute__((noinline)) int red_isum(int n) {
    int s = 0;
    for (int i = 0; i < n; i++) s += ia[i];
    return s;
}
__attribute__((noinline)) int red_isum_init(int n) {
    int s = 7;
    for (int i = 0; i < n; i++) s += ia[i];
    return s;
}
__attribute__((noinline)) int red_fixed65(void) {
    int s = 0;
    for (int i = 0; i < 65; i++) s += ia[i];
    return s;
}
__attribute__((noinline)) float red_fsum(int n) {
    float s = 0;
    for (int i = 0; i < n; i++) s += fa[i];
    return s;
}
__attribute__((noinline)) double red_dsum(int n) {
    double s = 0;
    for (int i = 0; i < n; i++) s += da[i];
    return s;
}
__attribute__((noinline)) float dot_f(int n) {
    float s = 0;
    for (int i = 0; i < n; i++) s += fa[i] * fb[i];
    return s;
}
__attribute__((noinline)) void saxpy(int n, float k) {
    for (int i = 0; i < n; i++) fo[i] = fa[i] * k + fb[i];
}
__attribute__((noinline)) void daxpy(int n, double k) {
    for (int i = 0; i < n; i++) dout[i] = da[i] * k + db[i];
}
__attribute__((noinline)) void sfill(float *y, float a, int n) {
    for (int i = 0; i < n; i++) y[i] = a;
}

static int fails;
#define CK(x) do { if (!(x)) { printf("FAIL %d\n", __LINE__); fails++; } } while (0)

int main(void) {
    for (int i = 0; i < 4096; i++) {
        ia[i] = (i % 13) - 6;
        fa[i] = 0.5f;
        fb[i] = 1.0f;
        da[i] = 0.25;
        db[i] = 2.0;
    }
    /* repeated fixed-trip reduction: stale accumulator lanes at
     * VLEN > 128 showed up on the second call */
    long want65 = 0;
    for (int i = 0; i < 65; i++) want65 += ia[i];
    CK(red_fixed65() == want65);
    CK(red_fixed65() == want65);

    static const int ns[] = {0, 1, 3, 4, 5, 63, 64, 65, 100, 1000, 4096};
    for (unsigned q = 0; q < sizeof ns / sizeof *ns; q++) {
        int n = ns[q];
        long want = 0;
        for (int i = 0; i < n; i++) want += ia[i];
        CK(red_isum(n) == want);
        CK(red_isum_init(n) == want + 7);
        CK(red_fsum(n) == 0.5f * (float)n);
        CK(red_dsum(n) == 0.25 * (double)n);
        CK(dot_f(n) == 0.5f * (float)n);
        saxpy(n, 2.5f);
        daxpy(n, -1.5);
        for (int i = 0; i < n; i++) {
            CK(fo[i] == 2.25f);
            CK(dout[i] == 1.625);
        }
        sfill(fo, 3.25f, n);
        for (int i = 0; i < n; i++) CK(fo[i] == 3.25f);
    }
    printf("rvv_autovec_reduction_splat: %d fails\n", fails);
    return fails != 0;
}
