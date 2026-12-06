/* Short and narrow-element constant-trip loops under -msve -O3 (Sprint 320): at most one
 * 128-bit vector of elements stays scalar (tools/verify/sve_qemu.sh checks whilelt), longer
 * loops vectorize. int8 and int16 loops used the 32-bit element size for WHILELT before. */
#include <stdint.h>
static int32_t a[64], b[64], c[64];
static int16_t sa[64], sb[64], sc[64];
static int8_t ba[64], bb[64], bc[64];
static double da[64], db[64], dc[64];
static int fails;
#define CHECK(c) do { if (!(c)) fails++; } while (0)
#define ADD(NAME, T, X, Y, Z, N) static void NAME(void) { for (int i = 0; i < N; i++) Z[i] = X[i] + Y[i]; }
ADD(i1, int32_t, a, b, c, 1) ADD(i4, int32_t, a, b, c, 4) ADD(i5, int32_t, a, b, c, 5) ADD(i37, int32_t, a, b, c, 37)
ADD(h8, int16_t, sa, sb, sc, 8) ADD(h9, int16_t, sa, sb, sc, 9)
ADD(b16, int8_t, ba, bb, bc, 16) ADD(b17, int8_t, ba, bb, bc, 17) ADD(b40, int8_t, ba, bb, bc, 40)
ADD(d2, double, da, db, dc, 2) ADD(d3, double, da, db, dc, 3)

int main(void) {
    for (int i = 0; i < 64; i++) { a[i] = i; b[i] = 10 * i; sa[i] = (int16_t)i; sb[i] = 3; ba[i] = (int8_t)i; bb[i] = 2; da[i] = i; db[i] = 0.5; }
#define RUN(F, Z, N, WANT) do { for (int i = 0; i < 64; i++) Z[i] = -1; F(); \
    for (int i = 0; i < 64; i++) CHECK(Z[i] == (i < N ? (WANT) : -1)); } while (0)
    RUN(i1, c, 1, 11 * i); RUN(i4, c, 4, 11 * i); RUN(i5, c, 5, 11 * i); RUN(i37, c, 37, 11 * i);
    RUN(h8, sc, 8, i + 3); RUN(h9, sc, 9, i + 3);
    RUN(b16, bc, 16, i + 2); RUN(b17, bc, 17, i + 2); RUN(b40, bc, 40, i + 2);
    RUN(d2, dc, 2, i + 0.5); RUN(d3, dc, 3, i + 0.5);
    return fails > 100 ? 100 : fails;
}
