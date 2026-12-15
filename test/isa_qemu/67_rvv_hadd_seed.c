/* Sprint 564: riscv64 -O3 reduction hadd seeded vredsum with the
 * accumulator itself, counting lane 0 twice per vector chunk
 * (04_ptr_arr sum 338 vs 239). Trip counts span one/multiple vector
 * iterations plus remainders; float reduction shares the emitter. */
#include <stdio.h>

static int isum(const int *a, int n) {
    int s = 0;
    for (int i = 0; i < n; i++) s += a[i];
    return s;
}

static float fsum(const float *a, int n) {
    float s = 0.0f;
    for (int i = 0; i < n; i++) s += a[i];
    return s;
}

int main(void) {
    int a[17];
    float f[9];
    for (int i = 0; i < 17; i++) a[i] = 10 * (i + 1);
    for (int i = 0; i < 9; i++) f[i] = (float)(i + 1);
    printf("i4=%d i5=%d i8=%d i9=%d i17=%d\n",
           isum(a, 4), isum(a, 5), isum(a, 8), isum(a, 9), isum(a, 17));
    printf("f8=%.1f f9=%.1f\n", (double)fsum(f, 8), (double)fsum(f, 9));
    return 0;
}
