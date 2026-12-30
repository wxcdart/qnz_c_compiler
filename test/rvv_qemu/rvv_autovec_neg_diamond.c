/* Sprint 1418: negated diamond arms/compare operands on the
 * scalable RVV path read the zero vector. Analysis admits OP_NEG
 * in a diamond chain (saw_neg), but the transform's 0 - x rewrite
 * was gated !is_scalable, so the negated value kept no vector
 * mapping and the select fell back to v_zero. The same file pins
 * the VLEN > 128 zero-vector bug: v_zero and the reduction
 * accumulator were zeroed for the fixed 4 lanes only, so scalable
 * loops at VLEN 256/512 read garbage upper lanes (visible on a
 * repeated reduction call, when the register holds stale lanes).
 * The vxorps zero idiom now zeroes VLMAX lanes in both emitters.
 * Runs -O0..-O3, with/without -mrvv, VLEN 128/256/512. */
#include <stdio.h>
#include <stdint.h>

static int fails;
#define CK(c) do { if (!(c)) { fails++; printf("FAIL %d\n", __LINE__); } } while (0)

static int32_t a[256], b[256], o[256];
static int16_t sa[256];

__attribute__((noinline)) static void cond_eq(int n) {
    for (int i = 0; i < n; i++) o[i] = a[i] == b[i] ? a[i] : -a[i];
}
__attribute__((noinline)) static void negabs(int n) {
    for (int i = 0; i < n; i++) o[i] = a[i] < 0 ? -a[i] : a[i];
}
__attribute__((noinline)) static void cond_neg_both(int n) {
    for (int i = 0; i < n; i++) o[i] = a[i] > b[i] ? -a[i] : -b[i];
}
__attribute__((noinline)) static void neg_cmp(int n) {
    for (int i = 0; i < n; i++) o[i] = -a[i] > b[i] ? a[i] : b[i];
}
__attribute__((noinline)) static void neg_mixed(int n) {
    for (int i = 0; i < n; i++) o[i] = sa[i] < 0 ? -sa[i] : a[i];
}
__attribute__((noinline)) static void cond_const(int n) {
    for (int i = 0; i < n; i++) o[i] = a[i] > 0 ? a[i] : 0;
}
__attribute__((noinline)) static int red_fixed(void) {
    int s = 0;
    for (int i = 0; i < 64; i++) s += a[i];
    return s;
}

int main(void) {
    for (int i = 0; i < 256; i++) {
        a[i] = i * 37 - 4000;
        b[i] = 100 - i * 3;
        sa[i] = (int16_t)(i * 13 - 1200);
    }
    static const int sizes[] = {0, 1, 3, 4, 5, 16, 17, 64, 65, 128};
    for (unsigned s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
        int n = sizes[s];
        cond_eq(n);
        for (int i = 0; i < n; i++) CK(o[i] == (a[i] == b[i] ? a[i] : -a[i]));
        negabs(n);
        for (int i = 0; i < n; i++) CK(o[i] == (a[i] < 0 ? -a[i] : a[i]));
        cond_neg_both(n);
        for (int i = 0; i < n; i++) CK(o[i] == (a[i] > b[i] ? -a[i] : -b[i]));
        neg_cmp(n);
        for (int i = 0; i < n; i++) CK(o[i] == (-a[i] > b[i] ? a[i] : b[i]));
        neg_mixed(n);
        for (int i = 0; i < n; i++) CK(o[i] == (sa[i] < 0 ? -sa[i] : a[i]));
        cond_const(n);
        for (int i = 0; i < n; i++) CK(o[i] == (a[i] > 0 ? a[i] : 0));
    }
    /* Repeated calls: stale accumulator lanes must not leak in. */
    {
        int want = 0;
        for (int i = 0; i < 64; i++) want += a[i];
        for (int r = 0; r < 3; r++) CK(red_fixed() == want);
    }
    if (fails) printf("rvv_autovec_neg_diamond: %d fails\n", fails);
    return fails ? 1 : 0;
}
