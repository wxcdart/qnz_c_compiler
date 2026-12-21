/* Precision-aware bit-field result reduction (Sprint 933).
 * A bit-field type's precision is its width: arithmetic whose common
 * type is the bit-field type wraps to the width, but a plain operand
 * with precision at least the width (unsigned long long vs a 33-bit
 * field) makes the common type the plain type and the full result
 * survives.  The old reduce masked every one-bit-field operation, so
 * big + s.bf lost the carry; unary -/~ never reduced; and __int128
 * fields bypassed the reduce entirely on the 128-bit path.  The mask
 * itself is correct and stays: s.bf + s.pad (int pad) still wraps. */
#include <stdio.h>

struct U33 { unsigned long long bf : 33; int pad; };
struct S33 { long long bf : 33; int pad; };
struct U40 { unsigned long long bf : 40; int pad; };
struct U63 { unsigned long long bf : 63; int pad; };
struct Narrow { unsigned int bf : 20; int pad; };
struct I128 { unsigned __int128 bf : 33; int pad; };
struct I128w { unsigned __int128 bf : 100; int pad; };
struct SI128 { __int128 bf : 33; int pad; };
struct I128off { unsigned __int128 a : 40; unsigned __int128 bf : 33; int pad; };

int main(void)
{
    int ok = 1;
    volatile struct U33 s;
    s.bf = 8589934591ULL; /* 2^33 - 1 */
    s.pad = 7;
    volatile unsigned long long big = 8589934591ULL;
    volatile long long sbig = 4294967295LL;
    volatile long lg = 7;
    volatile unsigned int ui = 7;

    /* Plain operand narrower than the field: reduce. */
    ok &= (s.bf + s.pad) == 6;
    ok &= (s.pad + s.bf) == 6;
    ok &= (s.bf + 7) == 6;
    ok &= (s.bf + ui) == 6;
    ok &= (s.bf * 2) == 8589934590ULL;
    ok &= (s.bf << 1) == 8589934590ULL;
    ok &= (s.bf ^ -1) == 0;
    ok &= (s.bf | -1) == 8589934591ULL;
    ok &= (s.bf + 7 > s.bf) == 0;

    /* Plain operand at least as wide as the field: no reduce. */
    ok &= (big + s.bf) == 17179869182ULL;
    ok &= (s.bf + big) == 17179869182ULL;
    ok &= (s.bf + lg) == 8589934598ULL;
    ok &= (s.bf + 7LL) == 8589934598ULL;
    ok &= (s.bf + 7ULL) == 8589934598ULL;
    ok &= (s.bf * 2ULL) == 17179869182ULL;
    ok &= (s.bf + 7LL > s.bf) == 1;
    ok &= (0ULL - s.bf) == 18446744065119617025ULL;

    /* Same member reduces; wider field wins between two fields. */
    ok &= (s.bf + s.bf) == 8589934590ULL;
    ok &= (s.bf * s.bf) == 1;
    volatile struct U40 e;
    e.bf = (1ULL << 40) - 1;
    e.pad = 7;
    ok &= (e.bf + e.pad) == 6;
    ok &= (e.bf + lg) == 1099511627782ULL;
    ok &= (s.bf + e.bf) == 8589934590ULL;
    volatile struct U63 b;
    b.bf = (1ULL << 63) - 1;
    b.pad = 7;
    ok &= (b.bf + b.pad) == 6;
    volatile struct Narrow n;
    n.bf = (1U << 20) - 1;
    n.pad = 7;
    ok &= (n.bf + n.pad) == 1048582; /* promoted: no reduce */

    /* Unary -/~ reduce to the field type. */
    ok &= (-s.bf) == 1;
    ok &= (~s.bf) == 0;
    ok &= (+s.bf) == 8589934591ULL;
    ok &= (!s.bf) == 0;

    /* Signed fields sign-extend after the mask. */
    volatile struct S33 g;
    g.bf = 4294967295LL; /* 2^32 - 1, signed 33-bit max */
    g.pad = 7;
    /* Signed overflow in the field type is UB, so the wrap itself is
     * pinned on the unsigned fields above; here the assignment
     * conversion sign-extends the masked pattern. */
    g.bf = 8589934591LL; /* 2^33 - 1 converts to -1 */
    ok &= g.bf == -1;
    g.bf = 4294967295LL;
    ok &= (-g.bf) == -4294967295LL;
    ok &= (~g.bf) == -4294967296LL;
    ok &= (sbig + g.bf) == 8589934590LL; /* plain 64-bit: no reduce */
    g.bf = -4294967296LL;                /* signed 33-bit min */
    ok &= (g.bf / -1LL) == 4294967296LL; /* plain divisor: no wrap */

    /* __int128 fields reduce on the 128-bit path, unary included. */
    volatile struct I128 i1;
    i1.bf = 8589934591ULL;
    i1.pad = 7;
    ok &= (i1.bf + i1.pad) == 6;
    ok &= (-i1.bf) == 1;
    ok &= (~i1.bf) == 0;
    ok &= (i1.bf + big) == 17179869182ULL;
    volatile struct I128w i2;
    i2.bf = ((unsigned __int128)1 << 100) - 1;
    i2.pad = 7;
    ok &= (i2.bf + i2.pad) == 6;
    ok &= (-i2.bf) == 1;
    ok &= (~i2.bf) == 0;
    volatile struct SI128 i3;
    i3.bf = 4294967295LL;
    i3.pad = 7;
    i3.bf = 8589934591LL;
    ok &= i3.bf == -1;
    i3.bf = 4294967295LL;
    ok &= (-i3.bf) == -4294967295LL;
    ok &= (~i3.bf) == -4294967296LL;

    /* Declared __int128 field at a nonzero bit offset (packed
     * straddle) and its assignment-expression value. */
    volatile struct I128off i4;
    i4.a = 0;
    ok &= (i4.bf = 8589934591ULL) == 8589934591ULL;
    i4.pad = 7;
    ok &= (i4.bf + i4.pad) == 6;
    ok &= (-i4.bf) == 1;
    ok &= (i1.bf += 7) == 6 && i1.bf == 6;

    /* Compound assignment still stores the wrapped field value. */
    struct U33 t = s;
    ok &= (t.bf += 7) == 6 && t.bf == 6;

    printf(ok ? "bitfield precision reduce ok\n" : "FAIL\n");
    return ok ? 0 : 1;
}
