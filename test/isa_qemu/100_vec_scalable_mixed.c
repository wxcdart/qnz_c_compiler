/* Sprint 680: scalable mixed-width vectorization. Integer 8/16-bit
 * widening loads and narrowing stores in 32-bit lanes now vectorize
 * on the scalable paths too (SVE ld1b/ld1sb/ld1h/ld1sh + st1b/st1h
 * under the whilelt predicate; RVV fractional-LMUL vle + vsext/vzext
 * and vnsrl + vse at the loop vl), unit-stride only. FP mixes,
 * mixed div/mod, mixed indexed/reduction and scalable strided
 * accesses stay refused, as do SVE indexed/cond-select loops:
 * those lowered to 4-lane sequences under a full-VL increment and
 * miscompiled at VL > 128 (stride2/cond below are the guards;
 * condmix vectorizes only on RVV). Also locks two scalable-splat
 * fixes: OP_SVE_DUP scalar source register class (the splat scalar
 * aliased the loop counter) and the RVV FP splat double-convert.
 * Scalar model on every target at -O0..-O3; the SVE/RVV copies of
 * this file run at VL 128/256/512 in the sve/rvv qemu gates. */
#include <stdio.h>

static int ia[512], io[512], ib[512];
static short sa[512], so[512];
static unsigned short ua[512];
static signed char ca[512];
static unsigned char uca[512], uco[512];
static float fa[512], fo[512];
static double da[512], do_[512];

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

static int fails;
#define CK(c) do { if (!(c)) { fails++; if (fails < 10) printf("FAIL line %d\n", __LINE__); } } while (0)

int main(void) {
    for (int i = 0; i < 512; i++) {
        ia[i] = i * 37 - 3000; ib[i] = 100 - i;
        sa[i] = (short)(i * 13 - 1200); ua[i] = (unsigned short)(i * 251);
        ca[i] = (signed char)(i - 96); uca[i] = (unsigned char)(i * 7);
        fa[i] = i * 0.5f - 10.0f; da[i] = i * 0.25;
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
    }
    fixed_trip(); for (int i = 0; i < 100; i++) CK(io[i] == sa[i] - ia[i]);
    if (fails) { printf("vec_scalable_mixed: %d failures\n", fails); return 1; }
    printf("vec_scalable_mixed: ok\n");
    return 0;
}
