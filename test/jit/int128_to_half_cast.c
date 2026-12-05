/* Regression (Sprint 302): an explicit cast from __int128 to _Float16 or
 * __bf16 must convert the full 128-bit value.  The half/bf16 cast branches
 * in lower_expr_cast ran before the __int128 -> float/double dispatch and
 * fed the GPR128 temp to a raw cvtsi2sd, which reads only the low 64 bits
 * as a signed int64: (unsigned __int128)(2^64 + 3) converted as 3, and
 * (__int128)1 << 70 converted as 0.  Values that fit in a signed int64
 * were accidentally correct, and the implicit conversion paths (which go
 * through zc_emit_int_to_fp) were never affected.  The cast now routes
 * through zc_emit_128_to_fp to a correctly rounded double first (a
 * 53-bit intermediate is exact for 11-bit and 8-bit-mantissa targets). */
#include <string.h>
#include <stdint.h>

static uint16_t hbits(_Float16 v) { uint16_t u; memcpy(&u, &v, 2); return u; }
static uint16_t bbits(__bf16 v) { uint16_t u; memcpy(&u, &v, 2); return u; }

__attribute__((noinline)) static _Float16 cvt_h(__int128 v) { return (_Float16)v; }
__attribute__((noinline)) static _Float16 cvt_hu(unsigned __int128 v) { return (_Float16)v; }
__attribute__((noinline)) static __bf16 cvt_b(__int128 v) { return (__bf16)v; }

int main(void) {
    volatile __int128 three = 3;
    volatile __int128 huge = (__int128)1 << 70;
    volatile __int128 neg_huge = -((__int128)1 << 70);
    volatile unsigned __int128 wrap = ((unsigned __int128)1 << 64) + 3;
    volatile unsigned __int128 top = (unsigned __int128)1 << 127;

    /* Constant forms. */
    if (hbits((_Float16)((__int128)3)) != 0x4200) return 1;        /* 3.0 */
    if (hbits((_Float16)((__int128)1 << 70)) != 0x7c00) return 2;   /* +inf */
    if (hbits((_Float16)((__int128)1 << 40)) != 0x7c00) return 3;   /* +inf */
    if (hbits((_Float16)(-((__int128)5))) != 0xc500) return 4;      /* -5.0 */

    /* Runtime forms (no constant folding). */
    if (hbits(cvt_h(three)) != 0x4200) return 5;
    if (hbits(cvt_h(huge)) != 0x7c00) return 6;
    if (hbits(cvt_h(neg_huge)) != 0xfc00) return 7;                 /* -inf */
    /* 2^64 + 3: the low 64 bits alone would convert as 3.0 (0x4200). */
    if (hbits(cvt_hu(wrap)) != 0x7c00) return 8;
    if (hbits(cvt_hu(top)) != 0x7c00) return 9;

    /* __bf16: 2^70 is finite in bfloat16 (bits 0x6280). */
    if (bbits(cvt_b(three)) != 0x4040) return 10;                   /* 3.0 */
    if (bbits(cvt_b(huge)) != 0x6280) return 11;                    /* 2^70 */
    if ((double)cvt_b(huge) != 0x1p+70) return 12;
    return 0;
}
