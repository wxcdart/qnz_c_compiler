/* Sprint 599: auto-vectorizer and SLP run at -O2 (promote_locals moves
 * late there, as at -O3). Known trips below two vector widths stay
 * scalar at -O2 under the cheap cost guard; larger and runtime trips
 * vectorize. Expected values are the scalar model on every target at
 * -O0..-O3. */
#include <stdio.h>

static float a[64], b[64], o[64];
static int ia[64], ib[64], io[64];

__attribute__((noinline)) static void f_small(void) {
    for (int i = 0; i < 4; i++) o[i] = a[i] + b[i];
}
__attribute__((noinline)) static void f_tail(void) {
    for (int i = 0; i < 7; i++) o[i] = a[i] * b[i];
}
__attribute__((noinline)) static void f_two(void) {
    for (int i = 0; i < 8; i++) o[i] = a[i] - b[i];
}
__attribute__((noinline)) static void f_big(void) {
    for (int i = 0; i < 64; i++) o[i] = a[i] + b[i] * 2.0f;
}
__attribute__((noinline)) static void f_rt(int n) {
    for (int i = 0; i < n; i++) o[i] = a[i] + b[i];
}
__attribute__((noinline)) static int i_sum(void) {
    int s = 0;
    for (int i = 0; i < 64; i++) s += ia[i];
    return s;
}
__attribute__((noinline)) static void i_rt(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] + ib[i];
}
__attribute__((noinline)) static void slp4(void) {
    o[0] = a[0] + b[0]; o[1] = a[1] + b[1];
    o[2] = a[2] + b[2]; o[3] = a[3] + b[3];
}

int main(void) {
    for (int i = 0; i < 64; i++) {
        a[i] = (float)(i - 20); b[i] = (float)(i % 7 - 3);
        ia[i] = i * 3 - 50; ib[i] = i % 11 - 5;
    }
    f_small();
    for (int i = 0; i < 4; i++) if (o[i] != a[i] + b[i]) return 1;
    f_tail();
    for (int i = 0; i < 7; i++) if (o[i] != a[i] * b[i]) return 2;
    f_two();
    for (int i = 0; i < 8; i++) if (o[i] != a[i] - b[i]) return 3;
    f_big();
    for (int i = 0; i < 64; i++) if (o[i] != a[i] + b[i] * 2.0f) return 4;
    int sizes[] = {-3, 0, 1, 3, 4, 5, 9, 17, 63, 64};
    for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; k++) {
        int n = sizes[k], e = n < 0 ? 0 : n;
        for (int i = 0; i < 64; i++) { o[i] = -999.0f; io[i] = -999; }
        f_rt(n); i_rt(n);
        for (int i = 0; i < 64; i++) {
            if (o[i] != (i < e ? a[i] + b[i] : -999.0f)) return 5;
            if (io[i] != (i < e ? ia[i] + ib[i] : -999)) return 6;
        }
    }
    int want = 0;
    for (int i = 0; i < 64; i++) want += ia[i];
    if (i_sum() != want) return 7;
    slp4();
    for (int i = 0; i < 4; i++) if (o[i] != a[i] + b[i]) return 8;
    printf("vec o2 ok\n");
    return 0;
}
