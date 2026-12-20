#ifndef ZERO_CC_X87_EXT80_FOLD_H
#define ZERO_CC_X87_EXT80_FOLD_H

#include <stdint.h>

/* Compile-time x87 arithmetic independent of the compiler host format.
 * Finite normalized operands are sig * 2^(exp-63). The working value
 * carries three low guard/round/sticky bits until final packing. */
typedef struct {
    uint64_t sig;
    uint16_t se;
} ZcExt80;

typedef unsigned __int128 ZcExt80Wide;

#define ZC_EXT80_IMP (UINT64_C(1) << 63)
#define ZC_EXT80_EMIN (-16382)
#define ZC_EXT80_EMAX 16383
#define ZC_EXT80_INF 0x7fff
#define ZC_EXT80_SIGN 0x8000

typedef enum { ZC_EXT80_FINITE, ZC_EXT80_ZERO, ZC_EXT80_INFINITY, ZC_EXT80_NAN } ZcExt80Class;

typedef struct {
    uint64_t sig;
    int exp;
    unsigned sign;
    ZcExt80Class cls;
} ZcExt80Unpacked;

static inline ZcExt80Unpacked zc_ext80_unpack(ZcExt80 x) {
    unsigned e = x.se & ZC_EXT80_INF;
    ZcExt80Unpacked u = {x.sig, (int)e - ZC_EXT80_INF / 2, x.se & ZC_EXT80_SIGN, ZC_EXT80_FINITE};
    if (e == ZC_EXT80_INF) {
        u.cls = x.sig == ZC_EXT80_IMP ? ZC_EXT80_INFINITY : ZC_EXT80_NAN;
    } else if (!x.sig) {
        u.cls = ZC_EXT80_ZERO;
    } else if (!e) {
        unsigned n = (unsigned)__builtin_clzll(x.sig);
        u.sig <<= n;
        u.exp = ZC_EXT80_EMIN - (int)n;
    }
    return u;
}

static inline ZcExt80 zc_ext80_quiet_nan(ZcExt80 x) {
    x.sig |= ZC_EXT80_IMP | (ZC_EXT80_IMP >> 1);
    return x;
}

static inline ZcExt80 zc_ext80_indefinite(void) {
    return (ZcExt80){ZC_EXT80_IMP | (ZC_EXT80_IMP >> 1), ZC_EXT80_SIGN | ZC_EXT80_INF};
}

static inline ZcExt80Wide zc_ext80_shift_jam(ZcExt80Wide v, int n) {
    if (n <= 0) return v;
    if (n >= 128) return v != 0;
    return (v >> n) | ((v << (128 - n)) != 0);
}

static inline ZcExt80 zc_ext80_round(unsigned sign, int exp, ZcExt80Wide w) {
    if (w >= ((ZcExt80Wide)ZC_EXT80_IMP << 4)) {
        w = zc_ext80_shift_jam(w, 1);
        exp++;
    }
    if (exp < ZC_EXT80_EMIN) {
        w = zc_ext80_shift_jam(w, ZC_EXT80_EMIN - exp);
        exp = ZC_EXT80_EMIN;
    }
    ZcExt80Wide sig = w >> 3;
    unsigned trail = (unsigned)w & 7;
    if (trail > 4 || (trail == 4 && (sig & 1))) sig++;
    if (sig >> 64) { sig >>= 1; exp++; }
    if (exp > ZC_EXT80_EMAX) return (ZcExt80){ZC_EXT80_IMP, sign | ZC_EXT80_INF};
    unsigned se = sig >= ZC_EXT80_IMP ? (unsigned)(exp + ZC_EXT80_INF / 2) : 0;
    return (ZcExt80){(uint64_t)sig, sign | se};
}

/* The exponent formats are identical. Expansion to binary128 is exact,
 * including subnormals; narrowing must round once from the full payload. */
static inline void zc_ext80_to_binary128(ZcExt80 x, uint64_t *lo, uint64_t *hi) {
    uint64_t fraction = x.sig & (ZC_EXT80_IMP - 1);
    *lo = fraction << 49;
    *hi = ((uint64_t)x.se << 48) | (fraction >> 15);
}

static inline ZcExt80 zc_ext80_from_binary128(uint64_t lo, uint64_t hi) {
    unsigned se = (unsigned)(hi >> 48);
    unsigned sign = se & ZC_EXT80_SIGN;
    unsigned e = se & ZC_EXT80_INF;
    uint64_t hi_fraction = hi & UINT64_C(0x0000ffffffffffff);
    if (e == ZC_EXT80_INF) {
        uint64_t sig = ZC_EXT80_IMP | (hi_fraction << 15) | (lo >> 49);
        if (hi_fraction || lo) sig |= ZC_EXT80_IMP >> 1;
        return (ZcExt80){sig, se};
    }
    ZcExt80Wide sig = ((ZcExt80Wide)hi_fraction << 64) | lo;
    if (e) sig |= (ZcExt80Wide)1 << 112;
    int exp = e ? (int)e - ZC_EXT80_INF / 2 : ZC_EXT80_EMIN;
    return zc_ext80_round(sign, exp, zc_ext80_shift_jam(sig, 46));
}

static inline ZcExt80 zc_ext80_addsub(ZcExt80 a, ZcExt80 b, int subtract) {
    ZcExt80Unpacked x = zc_ext80_unpack(a), y = zc_ext80_unpack(b);
    if (x.cls == ZC_EXT80_NAN) return zc_ext80_quiet_nan(a);
    if (y.cls == ZC_EXT80_NAN) return zc_ext80_quiet_nan(b);
    if (subtract) { y.sign ^= ZC_EXT80_SIGN; b.se ^= ZC_EXT80_SIGN; }
    if (x.cls == ZC_EXT80_INFINITY && y.cls == ZC_EXT80_INFINITY && x.sign != y.sign)
        return zc_ext80_indefinite();
    if (x.cls == ZC_EXT80_INFINITY) return a;
    if (y.cls == ZC_EXT80_INFINITY) return b;
    if (x.cls == ZC_EXT80_ZERO && y.cls == ZC_EXT80_ZERO) return (ZcExt80){0, x.sign & y.sign};
    if (x.cls == ZC_EXT80_ZERO) return b;
    if (y.cls == ZC_EXT80_ZERO) return a;
    if (x.exp < y.exp || (x.exp == y.exp && x.sig < y.sig)) {
        ZcExt80Unpacked tmp = x;
        x = y;
        y = tmp;
    }
    ZcExt80Wide wx = (ZcExt80Wide)x.sig << 3;
    ZcExt80Wide wy = zc_ext80_shift_jam((ZcExt80Wide)y.sig << 3, x.exp - y.exp);
    if (x.sign == y.sign) return zc_ext80_round(x.sign, x.exp, wx + wy);
    ZcExt80Wide w = wx - wy;
    if (!w) return (ZcExt80){0, 0};
    while (w < ((ZcExt80Wide)ZC_EXT80_IMP << 3)) { w <<= 1; x.exp--; }
    return zc_ext80_round(x.sign, x.exp, w);
}

static inline ZcExt80 zc_ext80_mul(ZcExt80 a, ZcExt80 b) {
    ZcExt80Unpacked x = zc_ext80_unpack(a), y = zc_ext80_unpack(b);
    unsigned sign = x.sign ^ y.sign;
    if (x.cls == ZC_EXT80_NAN) return zc_ext80_quiet_nan(a);
    if (y.cls == ZC_EXT80_NAN) return zc_ext80_quiet_nan(b);
    if (x.cls == ZC_EXT80_INFINITY || y.cls == ZC_EXT80_INFINITY) {
        if (x.cls == ZC_EXT80_ZERO || y.cls == ZC_EXT80_ZERO) return zc_ext80_indefinite();
        return (ZcExt80){ZC_EXT80_IMP, sign | ZC_EXT80_INF};
    }
    if (x.cls == ZC_EXT80_ZERO || y.cls == ZC_EXT80_ZERO) return (ZcExt80){0, sign};
    ZcExt80Wide product = (ZcExt80Wide)x.sig * y.sig;
    return zc_ext80_round(sign, x.exp + y.exp, zc_ext80_shift_jam(product, 60));
}

static inline ZcExt80 zc_ext80_div(ZcExt80 a, ZcExt80 b) {
    ZcExt80Unpacked x = zc_ext80_unpack(a), y = zc_ext80_unpack(b);
    unsigned sign = x.sign ^ y.sign;
    if (x.cls == ZC_EXT80_NAN) return zc_ext80_quiet_nan(a);
    if (y.cls == ZC_EXT80_NAN) return zc_ext80_quiet_nan(b);
    if ((x.cls == ZC_EXT80_ZERO && y.cls == ZC_EXT80_ZERO) ||
        (x.cls == ZC_EXT80_INFINITY && y.cls == ZC_EXT80_INFINITY)) return zc_ext80_indefinite();
    if (x.cls == ZC_EXT80_INFINITY || y.cls == ZC_EXT80_ZERO) return (ZcExt80){ZC_EXT80_IMP, sign | ZC_EXT80_INF};
    if (x.cls == ZC_EXT80_ZERO || y.cls == ZC_EXT80_INFINITY) return (ZcExt80){0, sign};
    /* Restoring division: calculate only the 67 significant bits plus
     * a remainder, never an intermediate rounded binary128 quotient. */
    int scale = x.sig < y.sig ? 67 : 66;
    ZcExt80Wide q = x.sig >= y.sig;
    ZcExt80Wide r = q ? x.sig - y.sig : x.sig;
    for (int i = 0; i < scale; i++) {
        r <<= 1;
        q <<= 1;
        if (r >= y.sig) { r -= y.sig; q |= 1; }
    }
    return zc_ext80_round(sign, x.exp - y.exp - (scale - 66), q | (r != 0));
}

#endif
