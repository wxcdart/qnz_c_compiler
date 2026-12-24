/* Sprint 1208: inclusive scalable RVV loops must include the last
 * lane. The AVL was bound - counter, which is zero at equality, so
 * vsetvli granted VL=0 and the loop neither processed the final
 * element nor advanced. Covers runtime/constant bounds, reversed
 * comparisons, empty and short tails, and the exclusive control. */
#include <stdio.h>
#include <stdint.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

__attribute__((noinline)) static void rt_le(int32_t *o, const int32_t *a, int n) {
    for (int i = 0; i <= n; i++) o[i] = a[i] + 1;
}
__attribute__((noinline)) static void rt_ge(int32_t *o, const int32_t *a, int n) {
    for (int i = 0; n >= i; i++) o[i] = a[i] + 2;
}
__attribute__((noinline)) static void rt_lt(int32_t *o, const int32_t *a, int n) {
    for (int i = 0; i < n; i++) o[i] = a[i] + 3;
}
__attribute__((noinline)) static void rt_le_from(int32_t *o, const int32_t *a, int n) {
    for (int i = 3; i <= n; i++) o[i] = a[i] + 5;
}
__attribute__((noinline)) static void const_le(int32_t *o, const int32_t *a) {
    for (int i = 0; i <= 36; i++) o[i] = a[i] + 4;
}
__attribute__((noinline)) static void const_ge(int32_t *o, const int32_t *a) {
    for (int i = 0; 36 >= i; i++) o[i] = a[i] + 6;
}

int main(void) {
    static int32_t a[64], o[64];
    for (int i = 0; i < 64; i++) a[i] = i * 3;
    for (int n = -1; n <= 40; n++) {
        for (int i = 0; i < 64; i++) o[i] = -7;
        rt_le(o, a, n);
        for (int i = 0; i < 64; i++) CHECK(o[i] == (i <= n ? a[i] + 1 : -7));
        for (int i = 0; i < 64; i++) o[i] = -7;
        rt_ge(o, a, n);
        for (int i = 0; i < 64; i++) CHECK(o[i] == (i <= n ? a[i] + 2 : -7));
        for (int i = 0; i < 64; i++) o[i] = -7;
        rt_lt(o, a, n);
        for (int i = 0; i < 64; i++) CHECK(o[i] == (i < n ? a[i] + 3 : -7));
        for (int i = 0; i < 64; i++) o[i] = -7;
        rt_le_from(o, a, n);
        for (int i = 0; i < 64; i++) CHECK(o[i] == (i >= 3 && i <= n ? a[i] + 5 : -7));
    }
    for (int i = 0; i < 64; i++) o[i] = -7;
    const_le(o, a);
    for (int i = 0; i < 64; i++) CHECK(o[i] == (i <= 36 ? a[i] + 4 : -7));
    for (int i = 0; i < 64; i++) o[i] = -7;
    const_ge(o, a);
    for (int i = 0; i < 64; i++) CHECK(o[i] == (i <= 36 ? a[i] + 6 : -7));
    return fails ? 1 : 0;
}
