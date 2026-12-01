/* Regression: loop_idiom (-O2) inserts a memset call. The per-call side tables
 * (float-argument spill slots) are indexed by call order, so the inserted call
 * must get its own entry; otherwise every later call in the function read the
 * previous call's slots and passed stack garbage as its float/double args
 * (flaky, stack-alignment dependent). Every call after the memset is checked. */
#include <stdio.h>

__attribute__((noinline)) double twice(double x) { return x * 2.0; }
__attribute__((noinline)) float addf(float a, float b) { return a + b; }
__attribute__((noinline)) double mix(int n, double x, float y) { return n + x + y; }

int main(void) {
    int z[16], w[16];
    for (int i = 0; i < 16; i++) z[i] = 0;      /* becomes memset(z, 0, 64) */
    double a = twice(3.5);
    for (int i = 0; i < 16; i++) w[i] = 0;      /* second memset */
    float b = addf(1.25f, 2.5f);
    double c = mix(4, 0.5, 1.5f);
    int s = 0;
    for (int i = 0; i < 16; i++) s += z[i] + w[i];
    printf("%.2f %.2f %.2f %d\n", a, (double)b, c, s);
    return (a == 7.0 && b == 3.75f && c == 6.0 && s == 0) ? 0 : 1;
}
