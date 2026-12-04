/* Regression: a vectorized inner loop (step = vector width) was then merged by
 * loop collapse as if it stepped by 1, giving overlapping accesses and wrong
 * output at -O3. Collapse now requires unit-step counters. */
#include <stdio.h>
__attribute__((noinline)) static void add2d(float *o, const float *a, const float *b) {
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 8; j++)
            o[i * 8 + j] = a[i * 8 + j] + b[i * 8 + j];
}
int main(void) {
    float a[64], b[64], o[64];
    for (int i = 0; i < 64; i++) { a[i] = i * 0.5f + 1; b[i] = (i % 7) + 0.25f; o[i] = -1; }
    add2d(o, a, b);
    for (int i = 0; i < 64; i++)
        if (o[i] != a[i] + b[i]) { printf("bad %d\n", i); return 1; }
    return 0;
}
