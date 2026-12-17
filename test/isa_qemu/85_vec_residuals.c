/* Sprint 646: vectorizer residuals.
 * 8+16-bit mixes (with and without 32-bit accesses) compute in dword
 * lanes; mixed-width strided narrow loads/stores and indexed 32-bit
 * gathers in mixed loops vectorize on fixed-width targets; constant
 * splats materialize on scalable SVE/RVV loops (dup/cpy, vmv/vfmv).
 * Expected values are the scalar model on every target at -O0..-O3,
 * including negative/zero/sub-width/tail runtime sizes. Narrow-store
 * runtime shapes vectorize with a scalar remainder clone whose temps
 * are renamed fresh (Sprint 646); canaries past n must survive. */
#include <stdio.h>

static int ia[256], io[256], ib[256];
static short sa[256], so[256];
static unsigned short ua[256];
static signed char ca[256];
static unsigned char uca[256];
static unsigned uu[256], uo[256];
static float fa[256], fo[256];
static double da[256], do_[256];

__attribute__((noinline)) static void mix816(int n) {
    for (int i = 0; i < n; i++) io[i] = ca[i] + sa[i];
}
__attribute__((noinline)) static void mix816u(int n) {
    for (int i = 0; i < n; i++) io[i] = uca[i] * 2 + ua[i];
}
__attribute__((noinline)) static void mix816_32(int n) {
    for (int i = 0; i < n; i++) io[i] = ca[i] + sa[i] + ia[i];
}
__attribute__((noinline)) static void mix816_store16_fixed(void) {
    for (int i = 0; i < 64; i++) so[i] = (short)(ca[i] + 1);
}
__attribute__((noinline)) static void mixed_strided_load(int n) {
    for (int i = 0; i < n; i++) io[i] = sa[2 * i] + 1;
}
__attribute__((noinline)) static void mixed_strided_load8(int n) {
    for (int i = 0; i < n; i++) io[i] = ca[3 * i] * 2;
}
__attribute__((noinline)) static void mixed_strided_store_fixed(void) {
    for (int i = 0; i < 64; i++) so[2 * i] = (short)(ia[i] + 1);
}
__attribute__((noinline)) static void mixed_gather32(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[ib[i]] + sa[i];
}
__attribute__((noinline)) static void splat_f(int n) {
    for (int i = 0; i < n; i++) fo[i] = fa[i] * 2.0f + 1.0f;
}
__attribute__((noinline)) static void splat_i(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] * 3 - 7;
}
__attribute__((noinline)) static void splat_d(int n) {
    for (int i = 0; i < n; i++) do_[i] = da[i] * 2.0;
}
__attribute__((noinline)) static void splat_store_const(int n) {
    for (int i = 0; i < n; i++) fo[i] = 1.5f;
}
__attribute__((noinline)) static void fp_widen(int n) {
    for (int i = 0; i < n; i++) do_[i] = (double)fa[i] * 2.0;
}
__attribute__((noinline)) static void fp_narrow_fixed(void) {
    for (int i = 0; i < 64; i++) fo[i] = (float)(da[i] * 2.0);
}
__attribute__((noinline)) static void fp_round_ctl(void) {
    for (int i = 0; i < 64; i++) fo[i] = (float)(da[i] * 2.0) + fa[i];
}
__attribute__((noinline)) static void triple(void) {
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 4; j++)
            for (int k = 0; k < 3; k++)
                fo[(i * 4 + j) * 3 + k] = fa[(i * 4 + j) * 3 + k] * 2.0f;
}
__attribute__((noinline)) static void collapse_init_ctl(void) {
    for (int i = 5; i < 64; i++)
        for (int j = 0; j < 3; j++) io[i * 3 + j] = 1;
}
__attribute__((noinline)) static void collapse_le_ctl(void) {
    for (int i = 0; i <= 63; i++)
        for (int j = 0; j < 3; j++) io[i * 3 + j] = 1;
}
__attribute__((noinline)) static void divmod_const(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] / 7 + ia[i] % 7;
}
__attribute__((noinline)) static void divmod_uconst(int n) {
    for (int i = 0; i < n; i++) uo[i] = uu[i] / 7u + uu[i] % 7u;
}
__attribute__((noinline)) static void narrow_store_rt(int n) {
    for (int i = 0; i < n; i++) so[i] = (short)(ia[i] + 1);
}
static unsigned char uco[256];
__attribute__((noinline)) static void narrow_store8_rt(int n) {
    for (int i = 0; i < n; i++) uco[i] = (unsigned char)(ia[i] + 1);
}

static long checksum_i(int n) {
    long s = 0;
    for (int i = 0; i < n; i++) s += io[i];
    return s;
}

int main(void) {
    static const int sizes[] = {-3, 0, 1, 3, 4, 5, 7, 16, 37, 64};
    for (int i = 0; i < 256; i++) {
        ia[i] = i * 3 - 100;
        ib[i] = (i * 7) % 64;
        sa[i] = (short)(1000 - i * 5);
        ua[i] = (unsigned short)(i * 11);
        ca[i] = (signed char)(i - 100);
        uca[i] = (unsigned char)(i * 3);
        uu[i] = (unsigned)(i * 37 + 5);
        fa[i] = (float)i * 0.5f - 10.0f;
        da[i] = (double)i * 0.25 - 5.0;
    }
    for (unsigned k = 0; k < sizeof(sizes) / sizeof(sizes[0]); k++) {
        int n = sizes[k];
        int m = n > 0 ? n : 0;
        mix816(n); printf("%ld ", checksum_i(m));
        mix816u(n); printf("%ld ", checksum_i(m));
        mix816_32(n); printf("%ld ", checksum_i(m));
        mixed_strided_load(n); printf("%ld ", checksum_i(m));
        mixed_strided_load8(n); printf("%ld ", checksum_i(m));
        mixed_gather32(n); printf("%ld ", checksum_i(m));
        splat_i(n); printf("%ld ", checksum_i(m));
        divmod_const(n); printf("%ld ", checksum_i(m));
        divmod_uconst(n);
        long su = 0;
        for (int i = 0; i < m; i++) su += (long)uo[i];
        printf("%ld ", su);
        splat_f(n);
        long sf = 0;
        for (int i = 0; i < m; i++) sf += (long)(fo[i] * 4.0f);
        printf("%ld ", sf);
        splat_d(n);
        long sd = 0;
        for (int i = 0; i < m; i++) sd += (long)(do_[i] * 4.0);
        printf("%ld ", sd);
        splat_store_const(n);
        long sc = 0;
        for (int i = 0; i < m; i++) sc += (long)(fo[i] * 2.0f);
        printf("%ld ", sc);
        for (int i = 0; i < 256; i++) { so[i] = 0x5a5a; uco[i] = 0xa5; }
        narrow_store_rt(n);
        narrow_store8_rt(n);
        long sn = 0;
        int bad = 0;
        for (int i = 0; i < m; i++) {
            sn += so[i];
            if (so[i] != (short)(ia[i] + 1)) bad++;
            if (uco[i] != (unsigned char)(ia[i] + 1)) bad++;
        }
        for (int i = m; i < 256; i++) {
            if (so[i] != 0x5a5a) bad++;
            if (uco[i] != 0xa5) bad++;
        }
        printf("%ld %d\n", sn, bad);
    }
    mix816_store16_fixed();
    long s = 0;
    for (int i = 0; i < 64; i++) s += so[i];
    printf("%ld ", s);
    fp_widen(37);
    {
        long sd = 0;
        for (int i = 0; i < 37; i++) sd += (long)(do_[i] * 4.0);
        printf("%ld ", sd);
    }
    fp_narrow_fixed();
    {
        long sf = 0;
        for (int i = 0; i < 64; i++) sf += (long)(fo[i] * 4.0f);
        printf("%ld ", sf);
    }
    fp_round_ctl();
    {
        long sf = 0;
        for (int i = 0; i < 64; i++) sf += (long)(fo[i] * 4.0f);
        printf("%ld ", sf);
    }
    triple();
    {
        long sf = 0;
        for (int i = 0; i < 96; i++) sf += (long)(fo[i] * 2.0f);
        printf("%ld ", sf);
    }
    for (int i = 0; i < 256; i++) io[i] = 0;
    collapse_init_ctl();
    {
        long si = 0; int first = -1;
        for (int i = 0; i < 256; i++) { si += io[i]; if (io[i] && first < 0) first = i; }
        printf("%ld %d ", si, first);
    }
    for (int i = 0; i < 256; i++) io[i] = 0;
    collapse_le_ctl();
    {
        long si = 0;
        for (int i = 0; i < 256; i++) si += io[i];
        printf("%ld\n", si);
    }
    mixed_strided_store_fixed();
    s = 0;
    for (int i = 0; i < 128; i += 2) s += so[i];
    printf("%ld\n", s);
    return 0;
}
