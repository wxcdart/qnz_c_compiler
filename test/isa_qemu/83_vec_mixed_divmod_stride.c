/* Sprint 619: vectorizer remaining refused shapes.
 * Mixed widths: 8/16-bit loads widened to dword-lane compute and
 * 32-bit compute narrowed to 8/16-bit stores auto-vectorize on
 * fixed-width targets (unit stride in each access's own elements;
 * narrow stores only on exact-trip loops, the scalar remainder
 * clone shape is refused).
 * Integer div/mod: div/mod by 1 and unsigned mod by a power of two
 * vectorize everywhere fixed-width; general 32-bit div/mod vectorizes
 * on RVV (vdiv/vrem/vdivu/vremu, divisor from a load chain); other
 * div/mod shapes and FP width mixes stay scalar (correctness
 * controls). Strided load/store (stride 2 and 3) is covered here as
 * the dedicated regression for the gather/scatter/strided lowering.
 * Expected values are the scalar model on every target at -O0..-O3,
 * including negative/zero/sub-width/tail runtime sizes. */
#include <stdio.h>

static int ia[192], io[192], ib[192];
static short sa[192], so[192];
static unsigned short ua[192];
static signed char ca[192];
static unsigned char uca[192], uco[192];
static unsigned uu[192], uv[192], uw[192];
static float fa[192], fo[192];

__attribute__((noinline)) static void widen_s16(int n) {
    for (int i = 0; i < n; i++) io[i] = sa[i] * 2 + 1;
}
__attribute__((noinline)) static void widen_u16(int n) {
    for (int i = 0; i < n; i++) io[i] = ua[i] + ia[i];
}
__attribute__((noinline)) static void widen_s8(int n) {
    for (int i = 0; i < n; i++) io[i] = ca[i] * 3;
}
__attribute__((noinline)) static void widen_u8(int n) {
    for (int i = 0; i < n; i++) io[i] = uca[i] + 5;
}
__attribute__((noinline)) static void narrow_s16(int n) {
    for (int i = 0; i < n; i++) so[i] = (short)(ia[i] * 2 + 1);
}
__attribute__((noinline)) static void narrow_u8(int n) {
    for (int i = 0; i < n; i++) uco[i] = (unsigned char)(ia[i] + 5);
}
__attribute__((noinline)) static void narrow_s16_fixed(void) {
    for (int i = 0; i < 64; i++) so[i] = (short)(ia[i] * 2 + 1);
}
__attribute__((noinline)) static void narrow_u8_fixed(void) {
    for (int i = 0; i < 64; i++) uco[i] = (unsigned char)(ia[i] + 5);
}
__attribute__((noinline)) static void umod_pow2(int n) {
    for (int i = 0; i < n; i++) uw[i] = uu[i] % 8u;
}
__attribute__((noinline)) static void div_one(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] / 1;
}
__attribute__((noinline)) static void mod_one(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] % 1;
}
__attribute__((noinline)) static void div_chain(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] / ib[i];
}
__attribute__((noinline)) static void mod_chain(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] % ib[i];
}
__attribute__((noinline)) static void udiv_chain(int n) {
    for (int i = 0; i < n; i++) uw[i] = uu[i] / uv[i];
}
__attribute__((noinline)) static void umod_chain(int n) {
    for (int i = 0; i < n; i++) uw[i] = uu[i] % uv[i];
}
__attribute__((noinline)) static void div_const_control(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] / 3;
}
__attribute__((noinline)) static void stride2_load(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[2 * i] + 1;
}
__attribute__((noinline)) static void stride2_store(int n) {
    for (int i = 0; i < n; i++) io[2 * i] = ia[i] + 1;
}
__attribute__((noinline)) static void stride3_load(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[3 * i] - 2;
}
__attribute__((noinline)) static void fstride2(int n) {
    for (int i = 0; i < n; i++) fo[i] = fa[2 * i] * 2.0f;
}

static int fails;

static void expect_io(int i, int want, int tag) {
    if (io[i] != want) {
        printf("FAIL tag=%d i=%d got=%d want=%d\n", tag, i, io[i], want);
        fails++;
    }
}

int main(void) {
    for (int i = 0; i < 192; i++) {
        ia[i] = i * 37 - 3000;
        ib[i] = (i % 7) + 1;
        sa[i] = (short)(i * 13 - 1200);
        ua[i] = (unsigned short)(i * 251);
        ca[i] = (signed char)(i - 96);
        uca[i] = (unsigned char)(i * 7);
        uu[i] = (unsigned)(i * 2654435761u >> 8);
        uv[i] = (unsigned)((i % 11) + 1);
        fa[i] = (float)i * 0.5f - 20.0f;
    }
    static const int sizes[] = {-3, 0, 1, 3, 4, 5, 7, 8, 15, 16, 17, 31, 33, 64};
    for (unsigned s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
        int n = sizes[s];
        int m = n > 0 ? n : 0;
        widen_s16(n);
        for (int i = 0; i < m; i++) expect_io(i, sa[i] * 2 + 1, 1);
        widen_u16(n);
        for (int i = 0; i < m; i++) expect_io(i, ua[i] + ia[i], 2);
        widen_s8(n);
        for (int i = 0; i < m; i++) expect_io(i, ca[i] * 3, 3);
        widen_u8(n);
        for (int i = 0; i < m; i++) expect_io(i, uca[i] + 5, 4);
        narrow_s16(n);
        for (int i = 0; i < m; i++)
            if (so[i] != (short)(ia[i] * 2 + 1)) { printf("FAIL tag=5 i=%d\n", i); fails++; }
        narrow_u8(n);
        for (int i = 0; i < m; i++)
            if (uco[i] != (unsigned char)(ia[i] + 5)) { printf("FAIL tag=6 i=%d\n", i); fails++; }
        umod_pow2(n);
        for (int i = 0; i < m; i++)
            if (uw[i] != uu[i] % 8u) { printf("FAIL tag=7 i=%d\n", i); fails++; }
        div_one(n);
        for (int i = 0; i < m; i++) expect_io(i, ia[i], 8);
        mod_one(n);
        for (int i = 0; i < m; i++) expect_io(i, 0, 9);
        div_chain(n);
        for (int i = 0; i < m; i++) expect_io(i, ia[i] / ib[i], 10);
        mod_chain(n);
        for (int i = 0; i < m; i++) expect_io(i, ia[i] % ib[i], 11);
        udiv_chain(n);
        for (int i = 0; i < m; i++)
            if (uw[i] != uu[i] / uv[i]) { printf("FAIL tag=12 i=%d\n", i); fails++; }
        umod_chain(n);
        for (int i = 0; i < m; i++)
            if (uw[i] != uu[i] % uv[i]) { printf("FAIL tag=13 i=%d\n", i); fails++; }
        div_const_control(n);
        for (int i = 0; i < m; i++) expect_io(i, ia[i] / 3, 14);
        if (n <= 64) {
            stride2_load(n);
            for (int i = 0; i < m; i++) expect_io(i, ia[2 * i] + 1, 15);
            for (int i = 0; i < 192; i++) io[i] = -777;
            stride2_store(n);
            for (int i = 0; i < m; i++) expect_io(2 * i, ia[i] + 1, 16);
            for (int i = 0; i < m; i++) expect_io(2 * i + 1, -777, 17);
            stride3_load(n);
            for (int i = 0; i < m; i++) expect_io(i, ia[3 * i] - 2, 18);
            fstride2(n);
            for (int i = 0; i < m; i++)
                if (fo[i] != fa[2 * i] * 2.0f) { printf("FAIL tag=19 i=%d\n", i); fails++; }
        }
    }
    narrow_s16_fixed();
    for (int i = 0; i < 64; i++)
        if (so[i] != (short)(ia[i] * 2 + 1)) { printf("FAIL tag=20 i=%d\n", i); fails++; }
    narrow_u8_fixed();
    for (int i = 0; i < 64; i++)
        if (uco[i] != (unsigned char)(ia[i] + 5)) { printf("FAIL tag=21 i=%d\n", i); fails++; }
    if (fails) {
        printf("83_vec_mixed_divmod_stride: %d failures\n", fails);
        return 1;
    }
    printf("83_vec_mixed_divmod_stride: ok\n");
    return 0;
}
