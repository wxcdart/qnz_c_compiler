/* sqrt and fma for bare-metal images, which link no libm. Integer only, round
 * to nearest even, no exception flags. Weak, so a C library's own win. */
#include <stdint.h>

#define WEAK __attribute__((weak))

typedef union { double d; uint64_t u; } zc_d;
typedef union { float f; uint32_t u; } zc_f;

#define ZC_SIGN 0x8000000000000000ULL
#define ZC_INF 0x7FF0000000000000ULL
#define ZC_NAN 0x7FF8000000000000ULL

/* Nonzero finite magnitude as m * 2^e with bit 52 of m set. */
static uint64_t unpack(uint64_t u, int *e) {
    uint64_t m = u & 0x000FFFFFFFFFFFFFULL;
    int x = (int)((u >> 52) & 0x7FF);
    if (x) m |= 1ULL << 52;
    else for (x = 1; !(m >> 52); x--) m <<= 1;
    *e = x - 1075;
    return m;
}

/* Root of a positive finite value to `prec` bits, as mantissa and exponent.
 * The restoring method of fdlibm's e_sqrt.c: one result bit per step. */
static uint64_t root(uint64_t u, int prec, int *e_out) {
    int e;
    uint64_t r = unpack(u, &e), q = 0, s = 0;
    e += 52;                       /* value = r / 2^52 * 2^e */
    if (e & 1) { r += r; e -= 1; }
    r += r;
    for (uint64_t t = 1ULL << 53; t >> (53 - prec); t >>= 1) {
        uint64_t sum = s + t;
        if (r >= sum) { s = sum + t; r -= sum; q += t; }
        r += r;
    }
    q >>= 53 - prec;               /* prec bits and one guard bit */
    if (r) q += q & 1;             /* a root is never exactly halfway */
    *e_out = e / 2;
    return q >> 1;
}

static double sqrt_bits(uint64_t u, int prec) {
    zc_d v;
    v.u = u;
    if ((u & ~ZC_SIGN) > ZC_INF) v.u = u | 0x0008000000000000ULL;
    else if (!(u & ~ZC_SIGN) || u == ZC_INF) v.u = u;
    else if (u & ZC_SIGN) v.u = ZC_NAN;
    else {
        int e;
        uint64_t m = root(u, prec, &e);
        /* m holds its leading one, which adds one to the exponent field. */
        v.u = ((uint64_t)(e + 1022) << 52) + (m << (53 - prec));
    }
    return v.d;
}

WEAK double sqrt(double x) {
    zc_d v;
    v.d = x;
    return sqrt_bits(v.u, 53);
}

WEAK float sqrtf(float x) {
    zc_f v;
    v.f = x;
    if ((v.u & 0x7FFFFFFFu) > 0x7F800000u) { v.u |= 0x00400000u; return v.f; }
    if (!(v.u & 0x7FFFFFFFu) || v.u == 0x7F800000u) return v.f;
    if (v.u & 0x80000000u) { v.u = 0x7FC00000u; return v.f; }
    uint64_t m = v.u & 0x007FFFFFu;
    int x2 = (int)(v.u >> 23);
    if (x2) m |= 0x00800000u;
    else for (x2 = 1; !(m >> 23); x2--) m <<= 1;
    /* The same value as a double, without calling a conversion helper. */
    uint64_t wide = ((uint64_t)(x2 - 127 + 1023) << 52) | ((m & 0x007FFFFFu) << 29);
    int e;
    uint64_t q = root(wide, 24, &e);
    v.u = (uint32_t)(((uint32_t)(e + 126) << 23) + (uint32_t)q);
    return v.f;
}

typedef struct { uint64_t hi, lo; } zc_u128;

static zc_u128 mul64(uint64_t a, uint64_t b) {
    uint64_t al = (uint32_t)a, ah = a >> 32, bl = (uint32_t)b, bh = b >> 32;
    uint64_t ll = al * bl, lh = al * bh, hl = ah * bl, hh = ah * bh;
    uint64_t mid = (ll >> 32) + (uint32_t)lh + (uint32_t)hl;
    zc_u128 r = {hh + (lh >> 32) + (hl >> 32) + (mid >> 32), (mid << 32) | (uint32_t)ll};
    return r;
}

static zc_u128 shl(zc_u128 a, int n) {
    if (n >= 64) { a.hi = a.lo << (n - 64); a.lo = 0; }
    else if (n > 0) { a.hi = (a.hi << n) | (a.lo >> (64 - n)); a.lo <<= n; }
    return a;
}

/* Right shift that keeps any lost bit in bit 0. */
static zc_u128 shr_sticky(zc_u128 a, int n) {
    zc_u128 r = {0, 0};
    if (n <= 0) return a;
    if (n >= 128) { r.lo = (a.hi | a.lo) != 0; return r; }
    if (n >= 64) {
        r.lo = a.hi >> (n - 64);
        if (a.lo || (n > 64 && (a.hi << (128 - n)))) r.lo |= 1;
        return r;
    }
    r.hi = a.hi >> n;
    r.lo = (a.lo >> n) | (a.hi << (64 - n));
    if (a.lo << (64 - n)) r.lo |= 1;
    return r;
}

static int top_bit(zc_u128 a) {
    uint64_t w = a.hi ? a.hi : a.lo;
    int n = a.hi ? 64 : 0;
    while (w >>= 1) n++;
    return n;
}

/* Round n * 2^e to a format with `prec` bits and smallest normal 2^emin,
 * returned as the bits of a double (float results are narrowed after). */
static uint64_t round_to(uint64_t sign, zc_u128 n, int e, int prec, int emin) {
    int k = top_bit(n) + e;        /* value is in [2^k, 2^(k+1)) */
    int emax = 1 - emin;
    int lsb = (k < emin ? emin : k) - (prec - 1);
    uint64_t m;
    if (lsb <= e) m = shl(n, e - lsb).lo;
    else {
        int drop = lsb - e - 2;     /* keep guard and sticky in bits 1, 0 */
        zc_u128 t = drop < 0 ? shl(n, -drop) : shr_sticky(n, drop);
        m = t.lo >> 2;
        if ((t.lo & 2) && ((t.lo & 1) || (m & 1))) m++;
    }
    if (!m) return sign;
    if (m >> prec) { m >>= 1; lsb++; }
    if (lsb + prec - 1 > emax) return sign | ZC_INF;
    /* Normalize into double's own layout. */
    int top = 0;
    for (uint64_t w = m; w >>= 1;) top++;
    int exp = lsb + top;
    if (exp < -1022) return sign | (m << (lsb + 1074));
    return sign | ((uint64_t)(exp + 1023) << 52) | ((m << (52 - top)) & 0x000FFFFFFFFFFFFFULL);
}

static uint64_t fma_bits(uint64_t x, uint64_t y, uint64_t z, int prec, int emin) {
    uint64_t ax = x & ~ZC_SIGN, ay = y & ~ZC_SIGN, az = z & ~ZC_SIGN;
    uint64_t ps = (x ^ y) & ZC_SIGN, zs = z & ZC_SIGN;
    if (ax > ZC_INF || ay > ZC_INF || az > ZC_INF) return ZC_NAN;
    if (ax == ZC_INF || ay == ZC_INF) {
        if (!ax || !ay || (az == ZC_INF && ps != zs)) return ZC_NAN;
        return ps | ZC_INF;
    }
    if (az == ZC_INF) return z;
    if (!ax || !ay) return az ? z : ps & zs;
    int ex, ey, ez;
    uint64_t mx = unpack(ax, &ex), my = unpack(ay, &ey);
    /* Product leading bit at 124 or 125, z's at 124. */
    zc_u128 p = shl(mul64(mx, my), 20);
    int ep = ex + ey - 20;
    if (!az) return round_to(ps, p, ep, prec, emin);
    uint64_t mz = unpack(az, &ez);
    zc_u128 q = {mz << 8, 0};
    ez -= 72;
    int e = ep > ez ? ep : ez;
    p = shr_sticky(p, e - ep);
    q = shr_sticky(q, e - ez);
    zc_u128 r;
    uint64_t sign = ps;
    if (ps == zs) {
        r.lo = p.lo + q.lo;
        r.hi = p.hi + q.hi + (r.lo < p.lo);
    } else {
        if (p.hi < q.hi || (p.hi == q.hi && p.lo < q.lo)) {
            zc_u128 t = p; p = q; q = t;
            sign = zs;
        }
        r.lo = p.lo - q.lo;
        r.hi = p.hi - q.hi - (p.lo < q.lo);
        if (!r.hi && !r.lo) return 0;
    }
    return round_to(sign, r, e, prec, emin);
}

WEAK double fma(double x, double y, double z) {
    zc_d a, b, c, r;
    a.d = x; b.d = y; c.d = z;
    r.u = fma_bits(a.u, b.u, c.u, 53, -1022);
    return r.d;
}

static uint64_t widen(uint32_t f) {
    uint64_t sign = (uint64_t)(f >> 31) << 63, m = f & 0x007FFFFFu;
    int x = (int)((f >> 23) & 0xFF);
    if (x == 0xFF) return sign | ZC_INF | (m << 29);
    if (!x) {
        if (!m) return sign;
        for (x = 1; !(m >> 23); x--) m <<= 1;
    }
    return sign | ((uint64_t)(x - 127 + 1023) << 52) | ((m & 0x007FFFFFu) << 29);
}

static uint32_t narrow_exact(uint64_t u) {
    uint32_t sign = (uint32_t)(u >> 63) << 31;
    uint64_t a = u & ~ZC_SIGN;
    if (a > ZC_INF) return 0x7FC00000u;
    if (a == ZC_INF) return sign | 0x7F800000u;
    if (!a) return sign;
    int e;
    uint64_t m = unpack(a, &e);     /* already rounded to float precision */
    int k = e + 52;
    if (k < -126) return sign | (uint32_t)(m >> (29 + (-126 - k)));
    return sign | ((uint32_t)(k + 127) << 23) | ((uint32_t)(m >> 29) & 0x007FFFFFu);
}

WEAK float fmaf(float x, float y, float z) {
    zc_f a, b, c, r;
    a.f = x; b.f = y; c.f = z;
    r.u = narrow_exact(fma_bits(widen(a.u), widen(b.u), widen(c.u), 24, -126));
    return r.f;
}
