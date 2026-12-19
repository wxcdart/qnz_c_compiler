#include <stdint.h>
#include <stdio.h>

__attribute__((noinline))
static void ubmax_gt(uint8_t * restrict dst, const uint8_t * restrict a, const uint8_t * restrict b, int n) {
    for (int i = 0; i < n; i++) {
        dst[i] = a[i] > b[i] ? a[i] : b[i];
    }
}

__attribute__((noinline))
static void ubmax_ge(uint8_t * restrict dst, const uint8_t * restrict a, const uint8_t * restrict b, int n) {
    for (int i = 0; i < n; i++) {
        dst[i] = a[i] >= b[i] ? a[i] : b[i];
    }
}

__attribute__((noinline))
static void ubmax_lt(uint8_t * restrict dst, const uint8_t * restrict a, const uint8_t * restrict b, int n) {
    for (int i = 0; i < n; i++) {
        dst[i] = a[i] < b[i] ? b[i] : a[i];
    }
}

__attribute__((noinline))
static void ubmax_le(uint8_t * restrict dst, const uint8_t * restrict a, const uint8_t * restrict b, int n) {
    for (int i = 0; i < n; i++) {
        dst[i] = a[i] <= b[i] ? b[i] : a[i];
    }
}

/* Negative cases: must NOT emit vpmaxub, must still compute exact scalar results. */
__attribute__((noinline))
static void sbmax_neg(int8_t * restrict dst, const int8_t * restrict a, const int8_t * restrict b, int n) {
    for (int i = 0; i < n; i++) {
        dst[i] = a[i] > b[i] ? a[i] : b[i];
    }
}

__attribute__((noinline))
static void ubmin_neg(uint8_t * restrict dst, const uint8_t * restrict a, const uint8_t * restrict b, int n) {
    for (int i = 0; i < n; i++) {
        dst[i] = a[i] < b[i] ? a[i] : b[i];
    }
}

__attribute__((noinline))
static void ubsel_neg(uint8_t * restrict dst, const uint8_t * restrict a, const uint8_t * restrict b,
                      const uint8_t * restrict c, const uint8_t * restrict d, int n) {
    for (int i = 0; i < n; i++) {
        dst[i] = a[i] > b[i] ? c[i] : d[i];
    }
}

__attribute__((noinline))
static void ubmax_alias_neg(uint8_t *dst, const uint8_t *a, const uint8_t *b, int n) {
    for (int i = 0; i < n; i++) {
        dst[i] = a[i] > b[i] ? a[i] : b[i];
    }
}

int main(void) {
    uint8_t a[140], b[140], c[140], d[140], out[140];
    int8_t sa[140], sb[140], sout[140];
    uint8_t edges[6] = {0x00, 0x01, 0x7f, 0x80, 0xfe, 0xff};
    for (int i = 0; i < 140; i++) {
        a[i] = (i < 6) ? edges[i] : (uint8_t)((i * 37 + 13) & 0xff);
        b[i] = (i < 6) ? edges[5 - i] : (uint8_t)((i * 53 + 7) & 0xff);
        c[i] = (uint8_t)(i ^ 0x55);
        d[i] = (uint8_t)(i ^ 0xaa);
        sa[i] = (int8_t)a[i];
        sb[i] = (int8_t)b[i];
    }
    int lens[] = {0, 1, 15, 63, 64, 65, 127, 128, 131};
    for (int li = 0; li < 9; li++) {
        int n = lens[li];
        ubmax_gt(out, a, b, n);
        for (int i = 0; i < n; i++) if (out[i] != (a[i] > b[i] ? a[i] : b[i])) return 1;
        ubmax_ge(out, a, b, n);
        for (int i = 0; i < n; i++) if (out[i] != (a[i] >= b[i] ? a[i] : b[i])) return 2;
        ubmax_lt(out, a, b, n);
        for (int i = 0; i < n; i++) if (out[i] != (a[i] < b[i] ? b[i] : a[i])) return 3;
        ubmax_le(out, a, b, n);
        for (int i = 0; i < n; i++) if (out[i] != (a[i] <= b[i] ? b[i] : a[i])) return 4;
        sbmax_neg(sout, sa, sb, n);
        for (int i = 0; i < n; i++) if (sout[i] != (sa[i] > sb[i] ? sa[i] : sb[i])) return 5;
        ubmin_neg(out, a, b, n);
        for (int i = 0; i < n; i++) if (out[i] != (a[i] < b[i] ? a[i] : b[i])) return 6;
        ubsel_neg(out, a, b, c, d, n);
        for (int i = 0; i < n; i++) if (out[i] != (a[i] > b[i] ? c[i] : d[i])) return 7;
        ubmax_alias_neg(out, a, b, n);
        for (int i = 0; i < n; i++) if (out[i] != (a[i] > b[i] ? a[i] : b[i])) return 8;
    }
    printf("avx512_ubmax ok\n");
    return 0;
}
