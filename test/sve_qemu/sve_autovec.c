/* Auto-vectorized loops under -msve -O3 (Sprint 318): odd trip counts, runtime bounds,
 * int and float, add/sub/mul, a reduction and a tail. Each loop is checked against a
 * scalar reference computed with volatile indexing so it cannot be vectorized. */
#include <stdint.h>
#define N 517
static int32_t a[N], b[N], c[N];
static float fa[N], fb[N], fc[N];
static int fails;
#define CHECK(c) do { if (!(c)) fails++; } while (0)

static void iadd(int32_t *o, const int32_t *x, const int32_t *y, int n) { for (int i = 0; i < n; i++) o[i] = x[i] + y[i]; }
static void isub(int32_t *o, const int32_t *x, const int32_t *y, int n) { for (int i = 0; i < n; i++) o[i] = x[i] - y[i]; }
static void imul(int32_t *o, const int32_t *x, const int32_t *y, int n) { for (int i = 0; i < n; i++) o[i] = x[i] * y[i]; }
static void fmuladd(float *o, const float *x, const float *y, int n) { for (int i = 0; i < n; i++) o[i] = x[i] * y[i] + x[i]; }
static void fadd(float *o, const float *x, const float *y, int n) { for (int i = 0; i < n; i++) o[i] = x[i] + y[i]; }
static int32_t isum(const int32_t *x, int n) { int32_t s = 0; for (int i = 0; i < n; i++) s += x[i]; return s; }

int main(void) {
    static const int ns[] = {0, 1, 3, 4, 5, 15, 16, 17, 63, 100, 517};
    for (int i = 0; i < N; i++) { a[i] = i - 7; b[i] = 3 * i + 1; fa[i] = (float)i * 0.5f; fb[i] = 2.0f; }
    for (unsigned k = 0; k < sizeof ns / sizeof ns[0]; k++) {
        int n = ns[k];
        for (int i = 0; i < N; i++) { c[i] = -999; fc[i] = -999.0f; }
        iadd(c, a, b, n);
        for (volatile int i = 0; i < N; i++) CHECK(c[i] == (i < n ? a[i] + b[i] : -999));
        for (int i = 0; i < N; i++) c[i] = -999;
        isub(c, a, b, n);
        for (volatile int i = 0; i < N; i++) CHECK(c[i] == (i < n ? a[i] - b[i] : -999));
        for (int i = 0; i < N; i++) c[i] = -999;
        imul(c, a, b, n);
        for (volatile int i = 0; i < N; i++) CHECK(c[i] == (i < n ? a[i] * b[i] : -999));
        fadd(fc, fa, fb, n);
        for (volatile int i = 0; i < N; i++) CHECK(fc[i] == (i < n ? fa[i] + fb[i] : -999.0f));
        for (int i = 0; i < N; i++) fc[i] = -999.0f;
        fmuladd(fc, fa, fb, n);
        for (volatile int i = 0; i < N; i++) CHECK(fc[i] == (i < n ? fa[i] * fb[i] + fa[i] : -999.0f));
        int32_t want = 0;
        for (volatile int i = 0; i < n; i++) want += a[i];
        CHECK(isum(a, n) == want);
    }
    return fails > 100 ? 100 : fails;
}
