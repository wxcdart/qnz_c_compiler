/* Regression: loop_idiom (-O2) must not turn a guarded store loop into memset.
 * `for (i) if (cond) t[i] = 0;` stores only for some i. */
#include <stdio.h>
typedef int v16 __attribute__((__vector_size__(64)));
__attribute__((noinline)) int guarded_vec(unsigned k, v16 *x) {
    v16 t = *x;
    for (int i = 0; i < 16; i++) if (!((k >> i) & 1)) t[i] = 0;
    return t[3] + t[4];
}
__attribute__((noinline)) int guarded_arr(unsigned k, int *a, int n) {
    int s = 0;
    for (int i = 0; i < n; i++) if ((k >> i) & 1) a[i] = 0;
    for (int i = 0; i < n; i++) s += a[i];
    return s;
}
int main(void) {
    v16 x;
    for (int i = 0; i < 16; i++) x[i] = i + 1;
    int a[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    printf("%d %d\n", guarded_vec(0x0F0F, &x), guarded_arr(0x0F, a, 8));
    return 0;
}
