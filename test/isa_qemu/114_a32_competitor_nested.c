/* Sprint 744: AArch32 plain float after a vector competitor was lost
 * (legacy FP window), and a nested function lost its 10th float.
 * Vector/_Float128/__int128 competitors are admitted to group
 * signatures; nested plain FP uses the full VFP lane placement.
 * (_Float128/__int128 shapes are probe-verified: the ARM reference
 * GCC has neither type.) */
#if defined(__arm__)
#include <stdio.h>
typedef float v32 __attribute__((vector_size(32)));
typedef float v4 __attribute__((vector_size(4)));
__attribute__((noinline)) static double f_v32(float x, v32 a, float y) {
    return x + a[0] + a[7] + y;
}
__attribute__((noinline)) static double f_v4(float x, v4 a, float y) {
    return x + a[0] + y;
}
int main(void) {
    v32 a = {1, 2, 3, 4, 5, 6, 7, 8};
    v4 b = {10};
    int base = 7;
    float nest(float p, float q, float r, float s, float t,
               float u, float v, float w, float x, float y) {
        return p + q + r + s + t + u + v + w + x + y + base;
    }
    printf("%g %g %g\n", f_v32(100, a, 1000), f_v4(1, b, 2),
           nest(1, 2, 3, 4, 5, 6, 7, 8, 9, 10));
    return 0;
}
#else
int main(void) { return 0; }
#endif
