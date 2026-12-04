/* Regression: loop collapsing flattened `for i for j` into one loop when the body
 * used the inner counter outside the i*M+j index (here b[j]), leaving j
 * unmaintained. Results must match the scalar model at every -O level. */
#include <stdio.h>
__attribute__((noinline)) static void rows(float *o, const float *a, const float *b) {
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 8; j++)
            o[i * 8 + j] = a[i * 8 + j] + b[j];
}
__attribute__((noinline)) static void cols(int *o, const int *a, const int *b) {
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            o[i * 4 + j] = a[i * 4 + j] * b[i];
}
int main(void) {
    float a[64], b[8], o[64];
    for (int i = 0; i < 64; i++) a[i] = (float)i;
    for (int j = 0; j < 8; j++) b[j] = 100.0f * (float)(j + 1);
    rows(o, a, b);
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 8; j++)
            if (o[i * 8 + j] != a[i * 8 + j] + b[j]) { printf("rows bad %d %d\n", i, j); return 1; }
    int ia[16], ib[4], io[16];
    for (int i = 0; i < 16; i++) ia[i] = i + 1;
    for (int i = 0; i < 4; i++) ib[i] = i + 2;
    cols(io, ia, ib);
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            if (io[i * 4 + j] != ia[i * 4 + j] * ib[i]) { printf("cols bad %d %d\n", i, j); return 2; }
    return 0;
}
