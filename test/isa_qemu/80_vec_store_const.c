/* Sprint 616: zero-load store-constant loops (o[i] = 1.5f) and
 * constant splats inside conditional diamonds (x > 0 ? x * 2 : x,
 * x > 1.5f ? x : y) auto-vectorize on fixed-width targets. The store
 * value chain proves a splattable in-body constant; an invariant
 * non-constant store and a pure-constant diamond arm stay scalar
 * (correctness controls). Expected values are the scalar model on
 * every target at -O0..-O3, including negative/zero/sub-width/tail
 * runtime sizes. */
#include <stdio.h>

static float fa[64], fo[64];
static double da[64], do_[64];
static int ia[64], io[64];
static short so[64];
static unsigned char co[64];

__attribute__((noinline)) static void f_fill(int n) {
    for (int i = 0; i < n; i++) fo[i] = 1.5f;
}
__attribute__((noinline)) static void f_fill_fixed(void) {
    for (int i = 0; i < 64; i++) fo[i] = -0.25f;
}
__attribute__((noinline)) static void d_fill(int n) {
    for (int i = 0; i < n; i++) do_[i] = 2.5;
}
__attribute__((noinline)) static void i_fill(int n) {
    for (int i = 0; i < n; i++) io[i] = -7;
}
__attribute__((noinline)) static void s_fill(int n) {
    for (int i = 0; i < n; i++) so[i] = 300;
}
__attribute__((noinline)) static void c_fill(int n) {
    for (int i = 0; i < n; i++) co[i] = 200;
}
__attribute__((noinline)) static void c_fill_fixed(void) {
    for (int i = 0; i < 64; i++) co[i] = 23;
}
__attribute__((noinline)) static void f_invariant(int n, float v) {
    for (int i = 0; i < n; i++) fo[i] = v;
}
__attribute__((noinline)) static void f_diamond_arith(int n) {
    for (int i = 0; i < n; i++) fo[i] = fa[i] > 0.0f ? fa[i] * 2.0f : fa[i];
}
__attribute__((noinline)) static void f_diamond_cmp(int n) {
    for (int i = 0; i < n; i++) fo[i] = fa[i] > 1.5f ? fa[i] : fa[i] + 0.5f;
}
__attribute__((noinline)) static void i_diamond_arith(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] > 3 ? ia[i] * 3 : ia[i];
}
__attribute__((noinline)) static void f_diamond_const_arm(int n) {
    for (int i = 0; i < n; i++) fo[i] = fa[i] > 0.0f ? 9.0f : fa[i];
}

static int check_f(float want, int n) {
    for (int i = 0; i < 64; i++) {
        float exp = (i < n) ? want : -99.0f;
        if (fo[i] != exp) return 1;
    }
    return 0;
}

int main(void) {
    static const int sizes[] = {-3, 0, 1, 3, 4, 5, 17, 63, 64};
    for (unsigned s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
        int n = sizes[s];
        for (int i = 0; i < 64; i++) {
            fo[i] = -99.0f; do_[i] = -99.0; io[i] = -99;
            so[i] = -99; co[i] = 99;
            fa[i] = (float)(i - 32) * 0.25f;
            ia[i] = i - 32;
        }
        f_fill(n);
        if (check_f(1.5f, n > 0 ? n : 0)) return 1;
        d_fill(n);
        for (int i = 0; i < 64; i++)
            if (do_[i] != ((i < n) ? 2.5 : -99.0)) return 2;
        i_fill(n);
        for (int i = 0; i < 64; i++)
            if (io[i] != ((i < n) ? -7 : -99)) return 3;
        s_fill(n);
        for (int i = 0; i < 64; i++)
            if (so[i] != ((i < n) ? 300 : -99)) return 4;
        c_fill(n);
        for (int i = 0; i < 64; i++)
            if (co[i] != ((i < n) ? 200 : 99)) return 5;
        f_invariant(n, 4.25f);
        if (check_f(4.25f, n > 0 ? n : 0)) return 6;
        f_diamond_arith(n);
        for (int i = 0; i < 64; i++) {
            float exp = (i < n) ? (fa[i] > 0.0f ? fa[i] * 2.0f : fa[i]) : -99.0f;
            if (fo[i] != exp) return 7;
        }
        f_diamond_cmp(n);
        for (int i = 0; i < 64; i++) {
            float exp = (i < n) ? (fa[i] > 1.5f ? fa[i] : fa[i] + 0.5f) : -99.0f;
            if (fo[i] != exp) return 8;
        }
        i_diamond_arith(n);
        for (int i = 0; i < 64; i++) {
            int exp = (i < n) ? (ia[i] > 3 ? ia[i] * 3 : ia[i]) : -99;
            if (io[i] != exp) return 9;
        }
        f_diamond_const_arm(n);
        for (int i = 0; i < 64; i++) {
            float exp = (i < n) ? (fa[i] > 0.0f ? 9.0f : fa[i]) : -99.0f;
            if (fo[i] != exp) return 10;
        }
    }
    f_fill_fixed();
    if (check_f(-0.25f, 64)) return 11;
    c_fill_fixed();
    for (int i = 0; i < 64; i++)
        if (co[i] != 23) return 12;
    printf("80 ok %.2f %d %d %d\n", (double)fo[63], io[63], so[63], co[63]);
    return 0;
}
