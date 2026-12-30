/* Sprint 1410: loop-invariant runtime integer scalar splats
 * (d[i] = s[i] * k + 1) on every target. Expected values are the
 * scalar model on every ISA at -O0..-O3, whether the loop vectorizes
 * (NEON/SVE/RVV/x86-64) or stays scalar (AArch32/RISC-V32 without V).
 * Sizes cover negative/zero trips and tails around the chunk. */
#include <stdio.h>

static int s[512], d[512], e[512];
static short ss[512], ds[512];
static signed char sc[512], dc[512];

__attribute__((noinline)) static void scale(int *o, const int *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = a[i] * k + 1; }
__attribute__((noinline)) static void scale_le(int *o, const int *a, int n, int k)
{ for (int i = 0; i <= n; i++) o[i] = a[i] * k + 1; }
__attribute__((noinline)) static void two(int *o, const int *a, int n, int k, int m)
{ for (int i = 0; i < n; i++) o[i] = a[i] * k + m; }
__attribute__((noinline)) static void fill(int *o, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = k; }
__attribute__((noinline)) static void second(int *o, int *p, const int *a, int n, int k)
{ for (int i = 0; i < n; i++) { o[i] = a[i] * k + 1; p[i] = a[i] + k; } }
__attribute__((noinline)) static void narrow16(short *o, const short *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = (short)(a[i] + k); }
__attribute__((noinline)) static void narrow8(signed char *o, const signed char *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = (signed char)(a[i] + k); }
__attribute__((noinline)) static void byte_mul(signed char *o, const signed char *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = (signed char)(a[i] * k + 1); }
__attribute__((noinline)) static void mutk(int *o, const int *a, int n, int k)
{ for (int i = 0; i < n; i++) { o[i] = a[i] * k + 1; k++; } }

static void init(void)
{
    for (int i = 0; i < 512; i++) {
        s[i] = i - 200; d[i] = -999; e[i] = -999;
        ss[i] = (short)(i - 100); ds[i] = -999;
        sc[i] = (signed char)(i % 61 - 30); dc[i] = -99;
    }
}

int main(void)
{
    int sizes[] = {-3, 0, 1, 3, 4, 5, 9, 17, 63, 64, 65, 255};
    for (unsigned q = 0; q < sizeof sizes / sizeof *sizes; q++) {
        int n = sizes[q], m = n < 0 ? 0 : n;
        init(); scale(d, s, n, n - 5);
        for (int i = 0; i < 512; i++)
            if (d[i] != (i < m ? s[i] * (n - 5) + 1 : -999)) return 1;
        init(); scale_le(d, s, n, 3);
        for (int i = 0; i < 512; i++)
            if (d[i] != (i <= n ? s[i] * 3 + 1 : -999)) return 2;
        init(); two(d, s, n, 7, -3);
        for (int i = 0; i < 512; i++)
            if (d[i] != (i < m ? s[i] * 7 - 3 : -999)) return 3;
        init(); fill(d, n, 12345);
        for (int i = 0; i < 512; i++)
            if (d[i] != (i < m ? 12345 : -999)) return 4;
        init(); second(d, e, s, n, -4);
        for (int i = 0; i < 512; i++)
            if (d[i] != (i < m ? s[i] * -4 + 1 : -999) ||
                e[i] != (i < m ? s[i] - 4 : -999)) return 5;
        init(); narrow16(ds, ss, n, 3);
        for (int i = 0; i < 512; i++)
            if (ds[i] != (i < m ? (short)(ss[i] + 3) : -999)) return 6;
        init(); narrow8(dc, sc, n, 3);
        for (int i = 0; i < 512; i++)
            if (dc[i] != (i < m ? (signed char)(sc[i] + 3) : -99)) return 7;
        init(); byte_mul(dc, sc, n, 3);
        for (int i = 0; i < 512; i++)
            if (dc[i] != (i < m ? (signed char)(sc[i] * 3 + 1) : -99)) return 8;
        init(); mutk(d, s, n, 7);
        for (int i = 0; i < 512; i++)
            if (d[i] != (i < m ? s[i] * (7 + i) + 1 : -999)) return 9;
    }
    printf("vec runtime splat ok\n");
    return 0;
}
