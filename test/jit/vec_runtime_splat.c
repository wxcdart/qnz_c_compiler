/* Sprint 1410: loop-invariant runtime integer scalar splats in
 * vectorized loops (d[i] = s[i] * k + 1, the copy_loop scale kernel).
 * The scalar is broadcast once before the loop (stride-0 128-bit load
 * on fixed-width targets, scalable dup on SVE/RVV); fixed-width
 * emission pins to 128 bits. Float/double scalars, mixed widths
 * and reductions followed in Sprint 1429 (see
 * vec_runtime_splat_fp_mixed_reduction.c); in-body invariant
 * arithmetic keeps refusing. Expected values are the
 * scalar model at every size, including negative/zero trips and
 * tails around the 128-bit chunk. */
#include <stdio.h>

#define M 512
static int s[M], d[M], e[M];
static short ss[M], ds[M];
static signed char sc[M], dc[M];
static float sf[M], df[M];
static int gk;

__attribute__((noinline)) static void scale(int *o, const int *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = a[i] * k + 1; }
__attribute__((noinline)) static void scale_le(int *o, const int *a, int n, int k)
{ for (int i = 0; i <= n; i++) o[i] = a[i] * k + 1; }
__attribute__((noinline)) static void scale64(int *o, const int *a, int k)
{ for (int i = 0; i < 64; i++) o[i] = a[i] * k + 1; }
__attribute__((noinline)) static void two(int *o, const int *a, int n, int k, int m)
{ for (int i = 0; i < n; i++) o[i] = a[i] * k + m; }
__attribute__((noinline)) static void fill(int *o, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = k; }
/* Narrow scalar param: the slot load is followed by an in-place
 * extend, which must not clear the splat map before the store. */
__attribute__((noinline)) static void fill8(signed char *o, int n, char k)
{ for (int i = 0; i < n; i++) o[i] = k; }
__attribute__((noinline)) static void localk(int *o, const int *a, int n, int x)
{ int k = x * 3 + 2; for (int i = 0; i < n; i++) o[i] = a[i] * k + 1; }
__attribute__((noinline)) static void second(int *o, int *p, const int *a, int n, int k)
{ for (int i = 0; i < n; i++) { o[i] = a[i] * k + 1; p[i] = a[i] + k; } }
__attribute__((noinline)) static void diamond(int *o, const int *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = a[i] > k ? a[i] : k; }
__attribute__((noinline)) static void narrow16(short *o, const short *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = (short)(a[i] + k); }
__attribute__((noinline)) static void narrow8(signed char *o, const signed char *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = (signed char)(a[i] + k); }
/* Refused shapes: must stay scalar-correct. */
__attribute__((noinline)) static void mutk(int *o, const int *a, int n, int k)
{ for (int i = 0; i < n; i++) { o[i] = a[i] * k + 1; k++; } }
__attribute__((noinline)) static void addrk(int *o, const int *a, int n, int k)
{ int *p = &k; for (int i = 0; i < n; i++) { o[i] = a[i] * k + 1; if (i == 3) *p = 100; } }
__attribute__((noinline)) static void globk(int *o, const int *a, int n)
{ for (int i = 0; i < n; i++) o[i] = a[i] * gk + 1; }
__attribute__((noinline)) static void floatk(float *o, const float *a, int n, float k)
{ for (int i = 0; i < n; i++) o[i] = a[i] * k + 1.0f; }
__attribute__((noinline)) static void invarith(int *o, const int *a, int n, int x, int y)
{ for (int i = 0; i < n; i++) o[i] = a[i] + x * y; }
__attribute__((noinline)) static int red(const int *a, int n, int k)
{ int t = 0; for (int i = 0; i < n; i++) t += a[i] * k; return t; }
/* Fixed-width byte multiply has no vector op: refused, not scalarized
 * under vector operands (sibling-probe miscompile, constant splat too). */
__attribute__((noinline)) static void byte_mul(signed char *o, const signed char *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = (signed char)(a[i] * k + 1); }

static void init(void)
{
    for (int i = 0; i < M; i++) {
        s[i] = i - 200; d[i] = -999; e[i] = -999;
        ss[i] = (short)(i - 100); ds[i] = -999;
        sc[i] = (signed char)(i % 61 - 30); dc[i] = -99;
        sf[i] = (float)(i - 100) * 0.5f; df[i] = -999.0f;
    }
}

int main(void)
{
    int sizes[] = {-3, 0, 1, 3, 4, 5, 9, 17, 63, 64, 65, 255};
    for (unsigned q = 0; q < sizeof sizes / sizeof *sizes; q++) {
        int n = sizes[q], m = n < 0 ? 0 : n;
        init(); scale(d, s, n, n - 5);
        for (int i = 0; i < M; i++)
            if (d[i] != (i < m ? s[i] * (n - 5) + 1 : -999)) return 1;
        init(); scale_le(d, s, n, 3);
        for (int i = 0; i < M; i++)
            if (d[i] != (i <= n ? s[i] * 3 + 1 : -999)) return 2;
        init(); two(d, s, n, 7, -3);
        for (int i = 0; i < M; i++)
            if (d[i] != (i < m ? s[i] * 7 - 3 : -999)) return 3;
        init(); fill(d, n, 12345);
        for (int i = 0; i < M; i++)
            if (d[i] != (i < m ? 12345 : -999)) return 4;
        init(); localk(d, s, n, 4);
        for (int i = 0; i < M; i++)
            if (d[i] != (i < m ? s[i] * 14 + 1 : -999)) return 5;
        init(); second(d, e, s, n, -4);
        for (int i = 0; i < M; i++)
            if (d[i] != (i < m ? s[i] * -4 + 1 : -999) ||
                e[i] != (i < m ? s[i] - 4 : -999)) return 6;
        init(); diamond(d, s, n, 10);
        for (int i = 0; i < M; i++)
            if (d[i] != (i < m ? (s[i] > 10 ? s[i] : 10) : -999)) return 7;
        init(); narrow16(ds, ss, n, 3);
        for (int i = 0; i < M; i++)
            if (ds[i] != (i < m ? (short)(ss[i] + 3) : -999)) return 8;
        init(); narrow8(dc, sc, n, 3);
        for (int i = 0; i < M; i++)
            if (dc[i] != (i < m ? (signed char)(sc[i] + 3) : -99)) return 9;
        init(); mutk(d, s, n, 7);
        for (int i = 0; i < M; i++)
            if (d[i] != (i < m ? s[i] * (7 + i) + 1 : -999)) return 10;
        init(); addrk(d, s, n, 7);
        for (int i = 0; i < M; i++)
            if (d[i] != (i < m ? s[i] * (i <= 3 ? 7 : 100) + 1 : -999)) return 11;
        init(); gk = 9; globk(d, s, n);
        for (int i = 0; i < M; i++)
            if (d[i] != (i < m ? s[i] * 9 + 1 : -999)) return 12;
        init(); floatk(df, sf, n, 2.5f);
        for (int i = 0; i < M; i++)
            if (df[i] != (i < m ? sf[i] * 2.5f + 1.0f : -999.0f)) return 13;
        init(); invarith(d, s, n, 6, 7);
        for (int i = 0; i < M; i++)
            if (d[i] != (i < m ? s[i] + 42 : -999)) return 14;
        init();
        int want = 0;
        for (int i = 0; i < m; i++) want += s[i] * 7;
        if (red(s, n, 7) != want) return 15;
        init(); byte_mul(dc, sc, n, 3);
        for (int i = 0; i < M; i++)
            if (dc[i] != (i < m ? (signed char)(sc[i] * 3 + 1) : -99)) return 16;
        init(); fill8(dc, n, 0x42);
        for (int i = 0; i < M; i++)
            if (dc[i] != (i < m ? 0x42 : -99)) return 18;
    }
    init(); scale64(d, s, 7);
    for (int i = 0; i < M; i++)
        if (d[i] != (i < 64 ? s[i] * 7 + 1 : -999)) return 17;
    /* Shifted overlap keeps sequential semantics via the alias guard
     * to the scalar clone (Sprint 685 oracle shape). */
    for (int shift = -3; shift <= 3; shift++) {
        int want[M];
        init();
        for (int i = 0; i < M; i++) want[i] = s[i];
        for (int i = 0; i < 40; i++) want[10 + shift + i] = want[10 + i] * 3 + 1;
        scale(s + 10 + shift, s + 10, 40, 3);
        for (int i = 0; i < M; i++)
            if (s[i] != want[i]) return 19;
    }
    printf("vec runtime splat ok\n");
    return 0;
}
