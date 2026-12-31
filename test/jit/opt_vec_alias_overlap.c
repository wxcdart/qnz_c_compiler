/* Sprint 1491: Joint 14 — auto-vectorize unknown-alias runtime guard and
 * loop-fusion dependence soundness across overlapping and disjoint pointers. */
#include <stdio.h>
#include <stdint.h>

__attribute__((noinline))
static void scale_int_rt(int *dst, const int *src, int n) {
    for (int i = 0; i < n; i++) dst[i] = src[i] * 2;
}

__attribute__((noinline))
static void add_float_rt(float *dst, const float *a, const float *b, int n) {
    for (int i = 0; i < n; i++) dst[i] = a[i] + b[i];
}

__attribute__((noinline))
static void scale_float_const16(float *dst, const float *src) {
    for (int i = 0; i < 16; i++) dst[i] = src[i] * 2.0f;
}

__attribute__((noinline))
static void add_float_const35(float *c, const float *a, const float *b) {
    for (int i = 0; i < 35; i++) c[i] = a[i] + b[i];
}

__attribute__((noinline))
static void scale_nonzero_init(int *dst, const int *src) {
    for (int i = 4; i < 20; i++) dst[i] = src[i] * 3;
}

__attribute__((noinline))
static void two_stores(int *p, int *q, int n) {
    for (int i = 0; i < n; i++) {
        p[i] = 1;
        q[i] = 2;
    }
}

__attribute__((noinline))
static void store_before_load(int *p, int *q, const int *r) {
    for (int i = 0; i < 16; i++) {
        p[i] = 7;
        q[i] = r[i] + 1;
    }
}

__attribute__((noinline))
static void fusion_raw_shift(int *a, int *b, int n) {
    for (int i = 0; i < n; i++) a[i] = i + 1;
    for (int i = 0; i < n; i++) b[i] = a[i + 1];
}

__attribute__((noinline))
static void fusion_unknown_alias(int *a, int *b, int n) {
    for (int i = 0; i < n; i++) a[i] = i * 2 + 1;
    for (int i = 0; i < n; i++) b[i] = a[i] + 10;
}

int main(void) {
    int fails = 0;

    /* 1. Runtime-bound int scale with forward overlap (dst == src + 1, +2),
     * in-place (dst == src), backward overlap (dst == src - 1), and disjoint. */
    static const int sizes[] = {0, 1, 3, 4, 15, 16, 17, 32};
    for (unsigned s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
        int n = sizes[s];
        int a[40], ref[40];
        for (int i = 0; i < 40; i++) { a[i] = (i == 0) ? 1 : (i + 3); ref[i] = a[i]; }
        scale_int_rt(a + 1, a, n);
        for (int i = 0; i < n; i++) ref[i + 1] = ref[i] * 2;
        for (int i = 0; i < 40; i++) if (a[i] != ref[i]) fails++;

        for (int i = 0; i < 40; i++) { a[i] = i + 2; ref[i] = a[i]; }
        scale_int_rt(a + 2, a, n);
        for (int i = 0; i < n; i++) ref[i + 2] = ref[i] * 2;
        for (int i = 0; i < 40; i++) if (a[i] != ref[i]) fails++;

        for (int i = 0; i < 40; i++) { a[i] = i + 5; ref[i] = a[i]; }
        scale_int_rt(a, a, n);
        for (int i = 0; i < n; i++) ref[i] = ref[i] * 2;
        for (int i = 0; i < 40; i++) if (a[i] != ref[i]) fails++;

        for (int i = 0; i < 40; i++) { a[i] = i + 7; ref[i] = a[i]; }
        scale_int_rt(a, a + 1, n);
        for (int i = 0; i < n; i++) ref[i] = ref[i + 1] * 2;
        for (int i = 0; i < 40; i++) if (a[i] != ref[i]) fails++;

        int d[40], r[40];
        for (int i = 0; i < 40; i++) { a[i] = i - 4; d[i] = -99; r[i] = -99; }
        scale_int_rt(d, a, n);
        for (int i = 0; i < n; i++) r[i] = a[i] * 2;
        for (int i = 0; i < 40; i++) if (d[i] != r[i]) fails++;
    }

    /* 2. Two-load float add: overlap on first load, second load, and disjoint. */
    {
        float x[24], y[24], ref[24];
        for (int i = 0; i < 24; i++) { x[i] = 1.0f; y[i] = 1.0f; ref[i] = 1.0f; }
        add_float_rt(x + 1, x, y, 16);
        for (int i = 0; i < 16; i++) ref[i + 1] = ref[i] + y[i];
        for (int i = 0; i < 24; i++) if (x[i] != ref[i]) fails++;

        for (int i = 0; i < 24; i++) { x[i] = 2.0f; y[i] = 1.0f; ref[i] = 1.0f; }
        add_float_rt(y + 1, x, y, 16);
        for (int i = 0; i < 16; i++) ref[i + 1] = x[i] + ref[i];
        for (int i = 0; i < 24; i++) if (y[i] != ref[i]) fails++;
    }

    /* 3. Constant-trip exact-multiple (16) and non-multiple (35) float loops. */
    {
        float f[40], ref[40];
        for (int i = 0; i < 40; i++) { f[i] = (i == 0) ? 1.0f : 3.0f; ref[i] = f[i]; }
        scale_float_const16(f + 1, f);
        for (int i = 0; i < 16; i++) ref[i + 1] = ref[i] * 2.0f;
        for (int i = 0; i < 40; i++) if (f[i] != ref[i]) fails++;

        float a[40], b[40], c[40];
        for (int i = 0; i < 40; i++) { a[i] = 1.0f; b[i] = 2.0f; c[i] = 0.0f; ref[i] = 1.0f; }
        add_float_const35(a + 1, a, b);
        for (int i = 0; i < 35; i++) ref[i + 1] = ref[i] + b[i];
        for (int i = 0; i < 40; i++) if (a[i] != ref[i]) fails++;

        for (int i = 0; i < 40; i++) { a[i] = (float)i; b[i] = (float)(i * 2); c[i] = -1.0f; }
        add_float_const35(c, a, b);
        for (int i = 0; i < 35; i++) if (c[i] != a[i] + b[i]) fails++;
    }

    /* 4. Non-zero counter init with overlap. */
    {
        int a[24], ref[24];
        for (int i = 0; i < 24; i++) { a[i] = i + 1; ref[i] = a[i]; }
        scale_nonzero_init(a + 1, a);
        for (int i = 4; i < 20; i++) ref[i + 1] = ref[i] * 3;
        for (int i = 0; i < 24; i++) if (a[i] != ref[i]) fails++;
    }

    /* 5. Multi-store WAW overlap (q == p + 1, p == q + 1, p == q). */
    {
        int buf[24], ref[24];
        for (int i = 0; i < 24; i++) { buf[i] = 0; ref[i] = 0; }
        two_stores(buf, buf + 1, 16);
        for (int i = 0; i < 16; i++) { ref[i] = 1; ref[i + 1] = 2; }
        for (int i = 0; i < 24; i++) if (buf[i] != ref[i]) fails++;

        for (int i = 0; i < 24; i++) { buf[i] = 0; ref[i] = 0; }
        two_stores(buf + 1, buf, 16);
        for (int i = 0; i < 16; i++) { ref[i + 1] = 1; ref[i] = 2; }
        for (int i = 0; i < 24; i++) if (buf[i] != ref[i]) fails++;
    }

    /* 6. Store-before-load overlap (p == r - 1: S0 < L0). */
    {
        int rbuf[24], qbuf[24], rref[24], qref[24];
        for (int i = 0; i < 24; i++) { rbuf[i] = i + 10; rref[i] = rbuf[i]; qbuf[i] = 0; qref[i] = 0; }
        store_before_load(rbuf, qbuf, rbuf + 1);
        for (int i = 0; i < 16; i++) { rref[i] = 7; qref[i] = rref[i + 1] + 1; }
        for (int i = 0; i < 24; i++) if (rbuf[i] != rref[i] || qbuf[i] != qref[i]) fails++;
    }

    /* 7. Adjacent-loop fusion RAW & unknown-alias pointer safety. */
    {
        int a[20], b[20];
        for (int i = 0; i < 20; i++) { a[i] = 100 + i; b[i] = 0; }
        fusion_raw_shift(a, b, 16);
        for (int i = 0; i < 15; i++) if (b[i] != i + 2) fails++;
        if (b[15] != 116) fails++;

        int u[20];
        for (int i = 0; i < 20; i++) u[i] = 0;
        fusion_unknown_alias(u, u + 1, 16);
        if (u[0] != 1 || u[1] != 11 || u[16] != 161) fails++;
    }

    if (fails) {
        printf("FAIL opt_vec_alias_overlap: %d mismatches\n", fails);
        return 1;
    }
    printf("PASS opt_vec_alias_overlap\n");
    return 0;
}
