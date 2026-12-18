/* Sprint 680: scalable mixed-width auto-vectorization under -mrvv
 * (see test/isa_qemu/100_vec_scalable_mixed.c for the full note).
 * Runs at VLEN 128/256/512, with and without -mrvv, -O0..-O3.
 * Sprint 693: fpmix/fwide/fnarrow vectorize only under the explicit
 * Zvfhmin opt-in (-mzvfhmin in tools/verify/rvv_qemu.sh, QEMU
 * v=true (QEMU 8.2 has no zvfhmin CPU property; its V CPU executes the converts), raw and text); without it they stay scalar (plain
 * V has no vfwcvt/vfncvt) and must still be bit-exact, including
 * Inf/NaN/subnormal lanes at vector tails. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

static int ia[512], io[512], ib[512];
static short sa[512], so[512];
static unsigned short ua[512];
static signed char ca[512];
static unsigned char uca[512], uco[512];
static float fa[512], fo[512], sf[512];
static double da[512], do_[512], sd[512];

__attribute__((noinline)) static void w_s16(int n) { for (int i = 0; i < n; i++) io[i] = sa[i] * 2 + 1; }
__attribute__((noinline)) static void w_u16(int n) { for (int i = 0; i < n; i++) io[i] = ua[i] + ia[i]; }
__attribute__((noinline)) static void w_s8(int n) { for (int i = 0; i < n; i++) io[i] = ca[i] * 3; }
__attribute__((noinline)) static void w_u8(int n) { for (int i = 0; i < n; i++) io[i] = uca[i] + 5; }
__attribute__((noinline)) static void n_s16(int n) { for (int i = 0; i < n; i++) so[i] = (short)(ia[i] * 2 + 1); }
__attribute__((noinline)) static void n_u8(int n) { for (int i = 0; i < n; i++) uco[i] = (unsigned char)(ia[i] + 5); }
__attribute__((noinline)) static void both16_8(int n) { for (int i = 0; i < n; i++) uco[i] = (unsigned char)(sa[i] + ia[i]); }
__attribute__((noinline)) static void both8_16(int n) { for (int i = 0; i < n; i++) so[i] = (short)(ca[i] * 100 + ia[i]); }
__attribute__((noinline)) static void fixed_trip(void) { for (int i = 0; i < 100; i++) io[i] = sa[i] - ia[i]; }
__attribute__((noinline)) static void stride2(int n) { for (int i = 0; i < n; i++) io[i] = ia[2 * i] + 1; }
__attribute__((noinline)) static void cond(int n) { for (int i = 0; i < n; i++) io[i] = ia[i] > ib[i] ? ia[i] : ib[i]; }
__attribute__((noinline)) static void condmix(int n) { for (int i = 0; i < n; i++) io[i] = sa[i] > 0 ? sa[i] : ia[i]; }
__attribute__((noinline)) static void fscale(int n) { for (int i = 0; i < n; i++) fo[i] = fa[i] * 2.5f + 1.5f; }
__attribute__((noinline)) static void fpmix(int n) { for (int i = 0; i < n; i++) do_[i] = fa[i] * 2.0 + da[i]; }
__attribute__((noinline)) static void fwide(int n) { for (int i = 0; i < n; i++) do_[i] = sf[i] * 1.0 + sd[i]; }
__attribute__((noinline)) static void fnarrow(int n) { for (int i = 0; i < n; i++) fo[i] = sd[i] * 1.0 + sf[i]; }
__attribute__((noinline)) static void fwide4(void) { for (int i = 0; i < 4; i++) do_[i] = sf[i] * 1.0 + sd[i]; }
__attribute__((noinline)) static void fnarrow4(void) { for (int i = 0; i < 4; i++) fo[i] = sd[i] * 1.0 + sf[i]; }

static int fails;
#define CK(c) do { if (!(c)) { fails++; if (fails < 10) printf("FAIL line %d\n", __LINE__); } } while (0)

int main(void) {
    for (int i = 0; i < 512; i++) {
        ia[i] = i * 37 - 3000; ib[i] = 100 - i;
        sa[i] = (short)(i * 13 - 1200); ua[i] = (unsigned short)(i * 251);
        ca[i] = (signed char)(i - 96); uca[i] = (unsigned char)(i * 7);
        fa[i] = i * 0.5f - 10.0f; da[i] = i * 0.25;
    }
    /* Sprint 693 specials at head/tail lane boundaries. */
    {
        static const uint32_t fbits[] = {0x7f800000u, 0xff800000u, 0x7fc00000u,
            0x00000001u, 0x007fffffu, 0x80000000u, 0x7f7fffffu, 0x3f800001u};
        static const uint64_t dbits[] = {0x7ff0000000000000ull, 0xfff0000000000000ull,
            0x7ff8000000000000ull, 0x0000000000000001ull, 0x000fffffffffffffull,
            0x8000000000000000ull, 0x47efffffe0000000ull, 0x3ff0000000000001ull};
        static const int at[] = {0, 1, 2, 3, 4, 5, 7, 8, 15, 16, 31, 32, 63, 100, 255, 256};
        for (int i = 0; i < 512; i++) { sf[i] = i * 0.375f - 20.0f; sd[i] = i * 0.125 - 5.0; }
        for (unsigned k = 0; k < sizeof(at) / sizeof(at[0]); k++) {
            memcpy(&sf[at[k]], &fbits[k % 8], 4);
            memcpy(&sd[at[k]], &dbits[k % 8], 8);
        }
    }
    static const int sizes[] = {-3, 0, 1, 3, 4, 5, 7, 8, 15, 16, 17, 31, 33, 64, 100, 257};
    for (unsigned s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
        int n = sizes[s];
        int m = n > 0 ? n : 0;
        w_s16(n); for (int i = 0; i < m; i++) CK(io[i] == sa[i] * 2 + 1);
        w_u16(n); for (int i = 0; i < m; i++) CK(io[i] == ua[i] + ia[i]);
        w_s8(n); for (int i = 0; i < m; i++) CK(io[i] == ca[i] * 3);
        w_u8(n); for (int i = 0; i < m; i++) CK(io[i] == uca[i] + 5);
        n_s16(n); for (int i = 0; i < m; i++) CK(so[i] == (short)(ia[i] * 2 + 1));
        n_u8(n); for (int i = 0; i < m; i++) CK(uco[i] == (unsigned char)(ia[i] + 5));
        both16_8(n); for (int i = 0; i < m; i++) CK(uco[i] == (unsigned char)(sa[i] + ia[i]));
        both8_16(n); for (int i = 0; i < m; i++) CK(so[i] == (short)(ca[i] * 100 + ia[i]));
        if (n <= 100) { stride2(n); for (int i = 0; i < m; i++) CK(io[i] == ia[2 * i] + 1); }
        cond(n); for (int i = 0; i < m; i++) CK(io[i] == (ia[i] > ib[i] ? ia[i] : ib[i]));
        condmix(n); for (int i = 0; i < m; i++) CK(io[i] == (sa[i] > 0 ? sa[i] : ia[i]));
        fscale(n); for (int i = 0; i < m; i++) CK(fo[i] == fa[i] * 2.5f + 1.5f);
        fpmix(n); for (int i = 0; i < m; i++) CK(do_[i] == fa[i] * 2.0 + da[i]);
        fwide(n);
        for (int i = 0; i < m; i++) {
            double want = sf[i] * 1.0 + sd[i]; uint64_t a, b;
            memcpy(&a, &do_[i], 8); memcpy(&b, &want, 8);
            /* NaN payloads are implementation-defined through FP
             * arithmetic; everything else (Inf, subnormal, zero
             * sign) must be bit-exact. */
            if (want == want) CK(a == b); else CK(do_[i] != do_[i]);
        }
        fnarrow(n);
        for (int i = 0; i < m; i++) {
            float want = sd[i] * 1.0 + sf[i]; uint32_t a, b;
            memcpy(&a, &fo[i], 4); memcpy(&b, &want, 4);
            if (want == want) CK(a == b); else CK(fo[i] != fo[i]);
        }
    }
    fixed_trip(); for (int i = 0; i < 100; i++) CK(io[i] == sa[i] - ia[i]);
    fwide4(); for (int i = 0; i < 4; i++) { double w = sf[i] * 1.0 + sd[i]; if (w == w) CK(do_[i] == w); else CK(do_[i] != do_[i]); }
    fnarrow4(); for (int i = 0; i < 4; i++) { float w = sd[i] * 1.0 + sf[i]; if (w == w) CK(fo[i] == w); else CK(fo[i] != fo[i]); }
    if (fails) { printf("vec_scalable_mixed: %d failures\n", fails); return 1; }
    printf("vec_scalable_mixed: ok\n");
    return 0;
}
