/* Sprint 739: _Decimal32 unary dereference must preserve exact 32-bit BID
 * bit patterns (including non-canonical / signaling-NaN-like patterns that
 * binary32 cvtss2sd would alter). Includes subscript, binary float, and
 * _Decimal64 controls. */
#include <stdint.h>
#include <string.h>

static uint32_t d32_bits(_Decimal32 v) {
    uint32_t w;
    memcpy(&w, &v, 4);
    return w;
}

static uint64_t d64_bits(_Decimal64 v) {
    uint64_t w;
    memcpy(&w, &v, 8);
    return w;
}

static uint32_t f32_bits(float v) {
    uint32_t w;
    memcpy(&w, &v, 4);
    return w;
}

__attribute__((noinline))
static _Decimal32 deref_d32(const _Decimal32 *p) {
    return *p;
}

__attribute__((noinline))
static _Decimal32 deref_d32_off(const _Decimal32 *p, int i) {
    return *(p + i);
}

int main(void) {
    static const uint32_t patterns[5] = {
        0x32800001u, /* +1 decimal */
        0xb2800000u, /* -0 decimal */
        0x7c000001u, /* BID signaling-NaN-like payload (cvtss2sd would quiet bit 22) */
        0x7f800001u, /* BID payload that looks like binary32 sNaN */
        0x0000002au, /* subnormal BID */
    };
    _Decimal32 arr[5];
    memcpy(arr, patterns, sizeof(arr));

    for (int i = 0; i < 5; i++) {
        _Decimal32 v_deref = deref_d32(&arr[i]);
        _Decimal32 v_off = deref_d32_off(arr, i);
        _Decimal32 v_sub = arr[i];
        if (d32_bits(v_deref) != patterns[i]) return 10 + i;
        if (d32_bits(v_off) != patterns[i]) return 20 + i;
        if (d32_bits(v_sub) != patterns[i]) return 30 + i;
    }

    /* Binary float deref control */
    float f = 1.5f;
    float *fp = &f;
    if (f32_bits(*fp) != 0x3fc00000u) return 40;

    /* _Decimal64 deref control */
    _Decimal64 d64 = 2.5dd;
    _Decimal64 *dp64 = &d64;
    if (d64_bits(*dp64) != d64_bits(d64)) return 41;

    return 0;
}
