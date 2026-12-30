/* Sprint 1429: runtime scalar splat follow-ups on fixed-width
 * targets: float/double scalar splats, mixed-width loops carrying a
 * runtime splat, and reductions carrying a runtime splat. The scalar
 * is broadcast once before the loop (stride-0 128-bit load, pinned
 * 128-bit emission); a runtime alias guard sends overlapping
 * single load/store pairs to the scalar clone (mixed widths: any
 * range overlap). Residuals stay scalar-correct: double scalar in
 * float lanes, int scalar converted in an FP body, pure runtime
 * diamond arm, multi-access mixed loops, float-rounding FP mix,
 * double-to-float narrowing mix. Expected values are the scalar
 * model at every size, including negative/zero trips and tails. */
#include <stdio.h>
#include <string.h>

#define M 512
static float fa[M], fb[M], fo[M];
static double da[M], db[M], dout[M];
static int ia[M], io[M];
static short sa[M], so[M];
static signed char ca[M], co[M];

__attribute__((noinline)) static void f_scale(float *o, const float *a, int n, float k)
{ for (int i = 0; i < n; i++) o[i] = a[i] * k + 1.0f; }
__attribute__((noinline)) static void d_scale(double *o, const double *a, int n, double k)
{ for (int i = 0; i < n; i++) o[i] = a[i] * k + 1.0; }
__attribute__((noinline)) static void f_fill(float *o, int n, float k)
{ for (int i = 0; i < n; i++) o[i] = k; }
__attribute__((noinline)) static void d_fill(double *o, int n, double k)
{ for (int i = 0; i < n; i++) o[i] = k; }
__attribute__((noinline)) static void f_local(float *o, const float *a, int n, float x)
{ float k = x * 3.0f + 0.5f; for (int i = 0; i < n; i++) o[i] = a[i] * k; }
__attribute__((noinline)) static void d_local(double *o, const double *a, int n, double x)
{ double k = x * 3.0 + 0.5; for (int i = 0; i < n; i++) o[i] = a[i] * k; }
__attribute__((noinline)) static void f_two(float *o, const float *a, int n, float k, float m)
{ for (int i = 0; i < n; i++) o[i] = a[i] * k + m; }
__attribute__((noinline)) static void f_dia(float *o, const float *a, int n, float k)
{ for (int i = 0; i < n; i++) o[i] = a[i] > k ? a[i] : k; }
__attribute__((noinline)) static void f_fixed(float *o, const float *a, float k)
{ for (int i = 0; i < 64; i++) o[i] = a[i] * k + 1.0f; }
__attribute__((noinline)) static void d_fixed(double *o, const double *a, double k)
{ for (int i = 0; i < 64; i++) o[i] = a[i] * k + 1.0; }
__attribute__((noinline)) static void mix_s_i(int *o, const short *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = a[i] * k + 1; }
__attribute__((noinline)) static void mix_i_s(short *o, const int *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = (short)(a[i] + k); }
__attribute__((noinline)) static void mix_c_s(short *o, const signed char *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = (short)(a[i] + k); }
__attribute__((noinline)) static void mix_s_c(signed char *o, const short *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = (signed char)(a[i] + k); }
__attribute__((noinline)) static void mix_c_i(int *o, const signed char *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = a[i] * k + 1; }
__attribute__((noinline)) static void mix_two(int *o, const short *a, const signed char *b, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = a[i] + b[i] + k; }
__attribute__((noinline)) static void fpmix_f_d(double *o, const float *a, int n, double k)
{ for (int i = 0; i < n; i++) o[i] = a[i] * k + 1.0; }
__attribute__((noinline)) static void fpmix_f_d_fk(double *o, const float *a, int n, float k)
{ for (int i = 0; i < n; i++) o[i] = a[i] * k + 1.0; }
__attribute__((noinline)) static void fpmix_d_f(float *o, const double *a, int n, double k)
{ for (int i = 0; i < n; i++) o[i] = (float)(a[i] * k + 1.0); }
__attribute__((noinline)) static void f_dk(float *o, const float *a, int n, double k)
{ for (int i = 0; i < n; i++) o[i] = (float)(a[i] * k + 1.0); }
__attribute__((noinline)) static void d_fk(double *o, const double *a, int n, float k)
{ for (int i = 0; i < n; i++) o[i] = a[i] * k + 1.0; }
__attribute__((noinline)) static void f_ik(float *o, const float *a, int n, int k)
{ for (int i = 0; i < n; i++) o[i] = a[i] * k + 1.0f; }
__attribute__((noinline)) static int red_i(const int *a, int n, int k)
{ int t = 0; for (int i = 0; i < n; i++) t += a[i] * k; return t; }
__attribute__((noinline)) static int red_i_add(const int *a, int n, int k)
{ int t = 0; for (int i = 0; i < n; i++) t += a[i] + k; return t; }
__attribute__((noinline)) static int red_i_fixed(const int *a, int k)
{ int t = 0; for (int i = 0; i < 64; i++) t += a[i] * k; return t; }
__attribute__((noinline)) static float red_f(const float *a, int n, float k)
{ float t = 0; for (int i = 0; i < n; i++) t += a[i] * k; return t; }
__attribute__((noinline)) static double red_d(const double *a, int n, double k)
{ double t = 0; for (int i = 0; i < n; i++) t += a[i] * k; return t; }
__attribute__((noinline)) static int red_dot(const int *a, const int *b, int n)
{ int t = 0; for (int i = 0; i < n; i++) t += a[i] * b[i]; return t; }
__attribute__((noinline)) static float red_fdot(const float *a, const float *b, int n)
{ float t = 0; for (int i = 0; i < n; i++) t += a[i] * b[i]; return t; }
__attribute__((noinline)) static int red_i_const(const int *a, int n)
{ int t = 0; for (int i = 0; i < n; i++) t += a[i] * 7; return t; }

static int overlap_checks(void)
{
    volatile int vn = 37;
    int n = vn; /* runtime bound: alias guard applies */
    /* Mixed wider/narrower store over the source buffer at every
     * shift: the alias guard must fall back to the scalar clone. */
    for (int shift = -40; shift <= 40; shift++) {
        static unsigned char buf[4096], ref[4096];
        for (int i = 0; i < 4096; i++) buf[i] = (unsigned char)(i * 37 + 11);
        memcpy(ref, buf, sizeof buf);
        short *ra = (short *)(ref + 1024);
        int *ro = (int *)(ref + 1024 + shift * 2);
        for (int i = 0; i < n; i++) ro[i] = ra[i] * 3 + 1;
        mix_s_i((int *)(buf + 1024 + shift * 2), (short *)(buf + 1024), n, 3);
        if (memcmp(buf, ref, sizeof buf)) return 40;
        for (int i = 0; i < 4096; i++) buf[i] = (unsigned char)(i * 53 + 7);
        memcpy(ref, buf, sizeof buf);
        int *ia2 = (int *)(ref + 1024);
        short *so2 = (short *)(ref + 1024 + shift * 2);
        for (int i = 0; i < n; i++) so2[i] = (short)(ia2[i] + 5);
        mix_i_s((short *)(buf + 1024 + shift * 2), (int *)(buf + 1024), n, 5);
        if (memcmp(buf, ref, sizeof buf)) return 41;
    }
    for (int shift = -20; shift <= 20; shift++) {
        static float fbuf[512], fref[512];
        static double dbuf[512], dref[512];
        for (int i = 0; i < 512; i++) { fbuf[i] = i * 0.5f - 100.0f; dbuf[i] = i * 0.25 - 50.0; }
        memcpy(fref, fbuf, sizeof fbuf);
        memcpy(dref, dbuf, sizeof dbuf);
        for (int i = 0; i < n; i++) fref[128 + shift + i] = fref[128 + i] * 2.5f + 1.0f;
        f_scale(fbuf + 128 + shift, fbuf + 128, n, 2.5f);
        if (memcmp(fbuf, fref, sizeof fbuf)) return 42;
        for (int i = 0; i < n; i++) dref[128 + shift + i] = dref[128 + i] * 2.5 + 1.0;
        d_scale(dbuf + 128 + shift, dbuf + 128, n, 2.5);
        if (memcmp(dbuf, dref, sizeof dbuf)) return 43;
    }
    for (int shift = -40; shift <= 40; shift++) {
        static unsigned char buf[8192], ref[8192];
        for (int i = 0; i < 8192; i++) buf[i] = (unsigned char)(i * 29 + 3);
        memcpy(ref, buf, sizeof buf);
        float *ra = (float *)(ref + 2048);
        double *ro = (double *)(ref + 2048 + shift * 4);
        for (int i = 0; i < n; i++) ro[i] = ra[i] * 2.5 + 1.0;
        fpmix_f_d((double *)(buf + 2048 + shift * 4), (float *)(buf + 2048), n, 2.5);
        if (memcmp(buf, ref, sizeof buf)) return 44;
    }
    return 0;
}

int main(void)
{
    for (int i = 0; i < M; i++) {
        fa[i] = (i - 100) * 0.5f; fb[i] = i * 0.25f;
        da[i] = (i - 100) * 0.5; db[i] = i * 0.25;
        ia[i] = i - 200; sa[i] = (short)(i - 100); ca[i] = (signed char)(i % 61 - 30);
    }
    int sizes[] = {-3, 0, 1, 3, 4, 5, 9, 17, 63, 64, 65, 255};
    for (unsigned q = 0; q < sizeof sizes / sizeof *sizes; q++) {
        int n = sizes[q], m = n < 0 ? 0 : n;
        for (int i = 0; i < M; i++) fo[i] = -999;
        f_scale(fo, fa, n, 2.5f);
        for (int i = 0; i < M; i++) if (fo[i] != (i < m ? fa[i] * 2.5f + 1.0f : -999)) return 1;
        for (int i = 0; i < M; i++) dout[i] = -999;
        d_scale(dout, da, n, 2.5);
        for (int i = 0; i < M; i++) if (dout[i] != (i < m ? da[i] * 2.5 + 1.0 : -999)) return 2;
        for (int i = 0; i < M; i++) fo[i] = -999;
        f_fill(fo, n, 3.25f);
        for (int i = 0; i < M; i++) if (fo[i] != (i < m ? 3.25f : -999)) return 3;
        for (int i = 0; i < M; i++) dout[i] = -999;
        d_fill(dout, n, 3.25);
        for (int i = 0; i < M; i++) if (dout[i] != (i < m ? 3.25 : -999)) return 4;
        for (int i = 0; i < M; i++) fo[i] = -999;
        f_local(fo, fa, n, 2.0f);
        for (int i = 0; i < M; i++) if (fo[i] != (i < m ? fa[i] * 6.5f : -999)) return 5;
        for (int i = 0; i < M; i++) dout[i] = -999;
        d_local(dout, da, n, 2.0);
        for (int i = 0; i < M; i++) if (dout[i] != (i < m ? da[i] * 6.5 : -999)) return 6;
        for (int i = 0; i < M; i++) io[i] = -999;
        mix_s_i(io, sa, n, 7);
        for (int i = 0; i < M; i++) if (io[i] != (i < m ? sa[i] * 7 + 1 : -999)) return 7;
        for (int i = 0; i < M; i++) so[i] = -999;
        mix_i_s(so, ia, n, 7);
        for (int i = 0; i < M; i++) if (so[i] != (i < m ? (short)(ia[i] + 7) : -999)) return 8;
        for (int i = 0; i < M; i++) so[i] = -999;
        mix_c_s(so, ca, n, 7);
        for (int i = 0; i < M; i++) if (so[i] != (i < m ? (short)(ca[i] + 7) : -999)) return 9;
        for (int i = 0; i < M; i++) co[i] = -99;
        mix_s_c(co, sa, n, 7);
        for (int i = 0; i < M; i++) if (co[i] != (i < m ? (signed char)(sa[i] + 7) : -99)) return 10;
        for (int i = 0; i < M; i++) io[i] = -999;
        mix_c_i(io, ca, n, 7);
        for (int i = 0; i < M; i++) if (io[i] != (i < m ? ca[i] * 7 + 1 : -999)) return 11;
        for (int i = 0; i < M; i++) dout[i] = -999;
        fpmix_f_d(dout, fa, n, 2.5);
        for (int i = 0; i < M; i++) if (dout[i] != (i < m ? fa[i] * 2.5 + 1.0 : -999)) return 12;
        for (int i = 0; i < M; i++) fo[i] = -999;
        fpmix_d_f(fo, da, n, 2.5);
        for (int i = 0; i < M; i++) if (fo[i] != (i < m ? (float)(da[i] * 2.5 + 1.0) : -999)) return 13;
        int wi = 0, wa = 0, wd = 0;
        float wf = 0, wfd = 0;
        double wdd = 0;
        for (int i = 0; i < m; i++) {
            wi += ia[i] * 7; wa += ia[i] + 7; wd += ia[i] * ia[i];
            wf += fa[i] * 2.5f; wfd += fa[i] * fb[i]; wdd += da[i] * 2.5;
        }
        if (red_i(ia, n, 7) != wi) return 14;
        if (red_i_add(ia, n, 7) != wa) return 15;
        if (red_i_const(ia, n) != wi) return 16;
        if (red_f(fa, n, 2.5f) != wf) return 17;
        if (red_d(da, n, 2.5) != wdd) return 18;
        if (red_dot(ia, ia, n) != wd) return 19;
        if (red_fdot(fa, fb, n) != wfd) return 20;
        for (int i = 0; i < M; i++) fo[i] = -999;
        f_dia(fo, fa, n, 10.5f);
        for (int i = 0; i < M; i++) if (fo[i] != (i < m ? (fa[i] > 10.5f ? fa[i] : 10.5f) : -999)) return 21;
        for (int i = 0; i < M; i++) io[i] = -999;
        mix_two(io, sa, ca, n, 7);
        for (int i = 0; i < M; i++) if (io[i] != (i < m ? sa[i] + ca[i] + 7 : -999)) return 22;
        for (int i = 0; i < M; i++) fo[i] = -999;
        f_two(fo, fa, n, 2.5f, -1.5f);
        for (int i = 0; i < M; i++) if (fo[i] != (i < m ? fa[i] * 2.5f - 1.5f : -999)) return 23;
        for (int i = 0; i < M; i++) dout[i] = -999;
        fpmix_f_d_fk(dout, fa, n, 2.5f);
        for (int i = 0; i < M; i++) if (dout[i] != (i < m ? fa[i] * 2.5 + 1.0 : -999)) return 24;
        for (int i = 0; i < M; i++) fo[i] = -999;
        f_dk(fo, fa, n, 2.5);
        for (int i = 0; i < M; i++) if (fo[i] != (i < m ? (float)(fa[i] * 2.5 + 1.0) : -999)) return 25;
        for (int i = 0; i < M; i++) dout[i] = -999;
        d_fk(dout, da, n, 2.5f);
        for (int i = 0; i < M; i++) if (dout[i] != (i < m ? da[i] * 2.5 + 1.0 : -999)) return 26;
        for (int i = 0; i < M; i++) fo[i] = -999;
        f_ik(fo, fa, n, 3);
        for (int i = 0; i < M; i++) if (fo[i] != (i < m ? fa[i] * 3 + 1.0f : -999)) return 27;
    }
    for (int i = 0; i < M; i++) fo[i] = -999;
    f_fixed(fo, fa, 2.5f);
    for (int i = 0; i < M; i++) if (fo[i] != (i < 64 ? fa[i] * 2.5f + 1.0f : -999)) return 30;
    for (int i = 0; i < M; i++) dout[i] = -999;
    d_fixed(dout, da, 2.5);
    for (int i = 0; i < M; i++) if (dout[i] != (i < 64 ? da[i] * 2.5 + 1.0 : -999)) return 31;
    {
        int w = 0;
        for (int i = 0; i < 64; i++) w += ia[i] * 7;
        if (red_i_fixed(ia, 7) != w) return 32;
    }
    int ov = overlap_checks();
    if (ov) return ov;
    printf("vec_runtime_splat_fp_mixed_reduction ok\n");
    return 0;
}
