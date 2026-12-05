/* Regression: a gather load from an array the same loop stores to must keep
 * scalar order. The vectorizer gathered all lanes before the vector store
 * wrote any, so a[i] = a[ix[i]] + 1 with ix all 0 gave {11,11,11,11}
 * instead of {11,12,12,12}. The scalar models use volatile so they cannot be vectorized themselves
 * (the old vec_runtime_gather model was, which is why it could not fail). */
#include <stdio.h>
__attribute__((noinline)) void ga(int *a, const int *ix, int n) { for (int i = 0; i < n; i++) a[i] = a[ix[i]] + 1; }
__attribute__((noinline)) void gcp(int *o, const int *s, const int *ix, int n) { for (int i = 0; i < n; i++) o[i] = s[ix[i]] * 2; }
__attribute__((noinline)) void gf(float *a, const int *ix, int n) { for (int i = 0; i < n; i++) a[i] = a[ix[i]] + 1.0f; }

int main(void) {
    int a[8] = { 10, 20, 30, 40, 50, 60, 70, 80 }, ix[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    ga(a, ix, 8);
    int want[8] = { 11, 12, 12, 12, 12, 12, 12, 12 };
    for (int i = 0; i < 8; i++) if (a[i] != want[i]) return 1;
    /* back-pointing but not constant index */
    int b[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }, jx[8] = { 0, 0, 1, 1, 2, 2, 3, 3 };
    ga(b, jx, 8);
    int wb[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    { volatile int *v = wb; for (int i = 0; i < 8; i++) v[i] = v[jx[i]] + 1; }
    for (int i = 0; i < 8; i++) if (b[i] != wb[i]) return 2;
    /* o aliases s (same array) */
    int c[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }, wc[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    gcp(c, c, jx, 8);
    { volatile int *v = wc; for (int i = 0; i < 8; i++) v[i] = v[jx[i]] * 2; }
    for (int i = 0; i < 8; i++) if (c[i] != wc[i]) return 3;
    float f[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }, wf[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    gf(f, ix, 8);
    { volatile float *v = wf; for (int i = 0; i < 8; i++) v[i] = v[ix[i]] + 1.0f; }
    for (int i = 0; i < 8; i++) if (f[i] != wf[i]) return 4;
    return 0;
}
