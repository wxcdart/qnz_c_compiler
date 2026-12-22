/* zero_rt/core/int128.c
 *
 * 128-bit integer division & modulo for ZeroCC's freestanding runtime.
 *
 * These are ZeroCC-owned (NOT libgcc's __divti3/__udivti3): the division is
 * implemented here in portable C using 64-bit halves only (no __int128, no
 * compiler-rt dependency), so it is fully freestanding and works on every
 * target ISA (x86-64, aarch64, riscv64, riscv32) with no external runtime.
 *
 * The public wrappers take the operands as four 64-bit halves and return the
 * 128-bit result via the System V (low,high) = (rax,rdx) / (x0,x1) / (a0,a1)
 * 128-bit integer-return convention. Callers (ZeroCC codegen) read the result
 * as a two-register value.
 *
 * C99 semantics: a/b truncates toward zero, a%b has the sign of a.
 */
#include <stdint.h>

#ifndef ZERO_RT_USE_INT128_TYPE
#if defined(__ILP32__) || defined(__arm__) || (defined(__riscv_xlen) && __riscv_xlen == 32)
#define ZERO_RT_USE_INT128_TYPE 0
#else
#define ZERO_RT_USE_INT128_TYPE 1
#endif
#endif

#if ZERO_RT_USE_INT128_TYPE
typedef unsigned __int128 zc_u128;
typedef __int128 zc_s128;
#endif

/* Unsigned 128 / 128 via restoring binary long division.
 * U = (u1<<64)|u0, V = (v1<<64)|v0, V != 0.
 * Quotient (q1<<64)|q0, remainder (r1<<64)|r0. 64-bit halves only. */
static void zc_udivmod128(uint64_t u0, uint64_t u1, uint64_t v0, uint64_t v1,
                          uint64_t *q0, uint64_t *q1, uint64_t *r0, uint64_t *r1) {
    uint64_t rl = 0, rh = 0, q0v = 0, q1v = 0;
    for (int i = 127; i >= 0; i--) {
        uint64_t ubit = (i >= 64) ? ((u1 >> (i - 64)) & 1ULL) : ((u0 >> i) & 1ULL);
        uint64_t carry = (rh >> 63) & 1ULL;
        rh = (rh << 1) | ((rl >> 63) & 1ULL);
        rl = (rl << 1) | ubit;
        int ge;
        if (carry) ge = 1;
        else if (rh > v1) ge = 1;
        else if (rh < v1) ge = 0;
        else ge = (rl >= v0);
        if (ge) {
            int b0 = (rl < v0);
            rl = rl - v0;
            int b1 = b0 ? (rh <= v1) : (rh < v1);
            rh = rh - v1 - (uint64_t)b0;
            (void)carry; (void)b1; /* top word clears (result < V < 2^128) */
            if (i >= 64) q1v |= (1ULL << (i - 64)); else q0v |= (1ULL << i);
        }
    }
    *q0 = q0v; *q1 = q1v; *r0 = rl; *r1 = rh;
}

static void zc_neg128(uint64_t *lo, uint64_t *hi) {
    *lo = ~*lo; *hi = ~*hi; *lo += 1; if (*lo == 0) *hi += 1;
}

/* Signed 128 / 128 (two's-complement halves in, halves out). */
static void zc_sdivmod128(uint64_t a0, uint64_t a1, uint64_t b0, uint64_t b1,
                          uint64_t *q0, uint64_t *q1, uint64_t *r0, uint64_t *r1) {
    int aneg = (int)(a1 >> 63), bneg = (int)(b1 >> 63);
    uint64_t ma0 = a0, ma1 = a1, mb0 = b0, mb1 = b1;
    if (aneg) zc_neg128(&ma0, &ma1);
    if (bneg) zc_neg128(&mb0, &mb1);
    uint64_t qa0, qa1, ra0, ra1;
    zc_udivmod128(ma0, ma1, mb0, mb1, &qa0, &qa1, &ra0, &ra1);
    /* INT128_MIN / -1 overflows (UB in C99); match GCC: q = INT128_MIN, r = 0. */
    if (a1 == 0x8000000000000000ULL && a0 == 0 &&
        b1 == 0xFFFFFFFFFFFFFFFFULL && b0 == 0xFFFFFFFFFFFFFFFFULL) {
        *q0 = a0; *q1 = a1; *r0 = 0; *r1 = 0;
        return;
    }
    if (aneg ^ bneg) zc_neg128(&qa0, &qa1); /* quotient sign = sign(a)*sign(b) */
    if (aneg) zc_neg128(&ra0, &ra1);        /* remainder sign = sign(a)       */
    *q0 = qa0; *q1 = qa1; *r0 = ra0; *r1 = ra1;
}

/* __int128 -> float/double, returned as the IEEE-754 bit pattern in an
 * integer register so the caller needs no FP return convention.
 * flags bit0: source is unsigned; bit1: result is float (else double).
 * Correctly rounded (round to nearest even) from the full 128-bit value;
 * 64-bit halves only (this file is also compiled by zerocc itself). */
static int zc_bit128(uint64_t lo, uint64_t hi, int n) {
    return (int)((n >= 64 ? (hi >> (n - 64)) : (lo >> n)) & 1ULL);
}
static int zc_low_bits_set128(uint64_t lo, uint64_t hi, int n) { /* any bit below n */
    if (n <= 0) return 0;
    if (n <= 64) return n == 64 ? lo != 0 : (lo & ((1ULL << n) - 1ULL)) != 0;
    return lo != 0 || (hi & ((1ULL << (n - 64)) - 1ULL)) != 0;
}
uint64_t zc_i128_to_fp_bits(uint64_t lo, uint64_t hi, uint64_t flags, uint64_t unused) {
    (void)unused;
    int is_unsigned = (int)(flags & 1ULL), to_f32 = (int)((flags >> 1) & 1ULL);
    uint64_t sign = 0;
    if (!is_unsigned && (hi >> 63)) { sign = 1; zc_neg128(&lo, &hi); }
    if (lo == 0 && hi == 0) return 0;
    int p = 127;
    while (!zc_bit128(lo, hi, p)) p--;
    int prec = to_f32 ? 24 : 53;
    uint64_t mant;
    if (p < prec) {
        mant = lo << (prec - 1 - p);          /* exact: value < 2^prec, hi == 0 */
    } else {
        int sh = p - (prec - 1);              /* bits dropped, >= 1 */
        uint64_t m_lo, m_hi;
        if (sh >= 64) { m_lo = hi >> (sh - 64); m_hi = 0; }
        else          { m_lo = (lo >> sh) | (sh ? (hi << (64 - sh)) : 0); m_hi = hi >> sh; }
        (void)m_hi;
        mant = m_lo;
        int half = zc_bit128(lo, hi, sh - 1);
        int sticky = zc_low_bits_set128(lo, hi, sh - 1);
        if (half && (sticky || (mant & 1ULL))) mant++;
        if (mant >> prec) { mant >>= 1; p++; }
    }
    if (to_f32) {
        if (p + 127 >= 255) return (sign << 31) | 0x7F800000ULL;
        return (sign << 31) | ((uint64_t)(p + 127) << 23) | (mant & 0x7FFFFFULL);
    }
    return (sign << 63) | ((uint64_t)(p + 1023) << 52) | (mant & 0xFFFFFFFFFFFFFULL);
}


/* Sprint 769: double -> __int128 / unsigned __int128, truncating, full
 * 128-bit range. Input is the IEEE-754 bit pattern in an integer
 * register (no FP argument convention needed); flags bit0: unsigned
 * target. On 32-bit targets dst is the address of the 16-byte result
 * object (address-form value model) and the return value is unused;
 * on 64-bit targets the result returns in the (lo,hi) register pair.
 * Out-of-range saturates (matching the <=64-bit FP->int clamp in
 * cast.c); NaN yields 0. 64-bit halves only. */
#if ZERO_RT_USE_INT128_TYPE
zc_u128 zc_fp_bits_to_i128(uint64_t bits, uint64_t flags, uint64_t dst, uint64_t unused)
{
    (void)unused; (void)dst;
#else
/* 32-bit: four word args (bits lo/hi, flags, dst address). */
uint64_t zc_fp_bits_to_i128(uint32_t bits_lo, uint32_t bits_hi, uint32_t flags, uint32_t dst32)
{
    uint64_t bits = ((uint64_t)bits_hi << 32) | bits_lo;
    uint64_t dst = dst32;
#endif
    int is_unsigned = (int)(flags & 1ULL);
    int sign = (int)(bits >> 63);
    int exp = (int)((bits >> 52) & 0x7FFULL);
    uint64_t frac = bits & 0xFFFFFFFFFFFFFULL;
    uint64_t lo = 0, hi = 0;
    if (exp == 0x7FF) {
        if (frac == 0) { /* infinity: saturate */
            if (!is_unsigned && sign) { hi = 0x8000000000000000ULL; }
            else if (is_unsigned && sign) { lo = hi = 0; }
            else { lo = ~0ULL; hi = is_unsigned ? ~0ULL : 0x7FFFFFFFFFFFFFFFULL; }
        } /* NaN: 0 */
    } else if (exp != 0) {
        uint64_t mant = frac | 0x10000000000000ULL; /* 53 bits */
        int e = exp - 1023;                          /* value in [2^e, 2^(e+1)) */
        if (is_unsigned && sign) {
            lo = hi = 0;
        } else if (e >= (is_unsigned ? 128 : 127) &&
                   !(!is_unsigned && sign && e == 127 && mant == 0x10000000000000ULL)) {
            if (!is_unsigned && sign) { hi = 0x8000000000000000ULL; }
            else { lo = ~0ULL; hi = is_unsigned ? ~0ULL : 0x7FFFFFFFFFFFFFFFULL; }
        } else {
            int sh = e - 52;
            if (sh >= 64)      { hi = mant << (sh - 64); lo = 0; }
            else if (sh >= 0)  { lo = mant << sh; hi = sh ? mant >> (64 - sh) : 0; }
            else if (sh > -64) { lo = mant >> (-sh); hi = 0; }
            if (sign && !is_unsigned) zc_neg128(&lo, &hi);
        }
    }
    if (dst) {
        uint32_t *w = (uint32_t *)(uintptr_t)dst;
        w[0] = (uint32_t)lo; w[1] = (uint32_t)(lo >> 32);
        w[2] = (uint32_t)hi; w[3] = (uint32_t)(hi >> 32);
    }
#if ZERO_RT_USE_INT128_TYPE
    return (zc_u128)((zc_u128)hi << 64) | lo;
#else
    return lo;
#endif
}

#if !ZERO_RT_USE_INT128_TYPE
/* Sprint 809: 128-bit div/mod for 32-bit targets, where __int128 is
 * address-form (the temp holds the address of a 16-byte object) and the
 * four-64-bit-halves wrappers above do not exist. Operands and result
 * move through object addresses; flags bit0: unsigned, bit1: remainder
 * (else quotient). Same restoring division and C99 truncation as the
 * 64-bit wrappers; division by zero yields quotient all-ones and
 * remainder = dividend, matching zc_udivmod128 with V == 0. */
uint32_t zc_divmod128_w32(uint32_t a_addr, uint32_t b_addr,
                          uint32_t flags, uint32_t dst_addr) {
    const uint32_t *a = (const uint32_t *)(uintptr_t)a_addr;
    const uint32_t *b = (const uint32_t *)(uintptr_t)b_addr;
    uint32_t *dst = (uint32_t *)(uintptr_t)dst_addr;
    uint64_t a0 = (uint64_t)a[0] | ((uint64_t)a[1] << 32);
    uint64_t a1 = (uint64_t)a[2] | ((uint64_t)a[3] << 32);
    uint64_t b0 = (uint64_t)b[0] | ((uint64_t)b[1] << 32);
    uint64_t b1 = (uint64_t)b[2] | ((uint64_t)b[3] << 32);
    uint64_t q0, q1, r0, r1;
    if (flags & 1u) zc_udivmod128(a0, a1, b0, b1, &q0, &q1, &r0, &r1);
    else zc_sdivmod128(a0, a1, b0, b1, &q0, &q1, &r0, &r1);
    uint64_t lo = (flags & 2u) ? r0 : q0;
    uint64_t hi = (flags & 2u) ? r1 : q1;
    dst[0] = (uint32_t)lo; dst[1] = (uint32_t)(lo >> 32);
    dst[2] = (uint32_t)hi; dst[3] = (uint32_t)(hi >> 32);
    return 0;
}
#endif

#if ZERO_RT_USE_INT128_TYPE

unsigned __int128 zc_udiv128(uint64_t a0, uint64_t a1, uint64_t b0, uint64_t b1) {
    uint64_t q0, q1, r0, r1;
    zc_udivmod128(a0, a1, b0, b1, &q0, &q1, &r0, &r1);
    return (zc_u128)((zc_u128)q1 << 64) | q0;
}
unsigned __int128 zc_umod128(uint64_t a0, uint64_t a1, uint64_t b0, uint64_t b1) {
    uint64_t q0, q1, r0, r1;
    zc_udivmod128(a0, a1, b0, b1, &q0, &q1, &r0, &r1);
    return (zc_u128)((zc_u128)r1 << 64) | r0;
}

__int128 zc_sdiv128(uint64_t a0, uint64_t a1, uint64_t b0, uint64_t b1) {
    uint64_t q0, q1, r0, r1;
    zc_sdivmod128(a0, a1, b0, b1, &q0, &q1, &r0, &r1);
    return (zc_s128)((zc_u128)q1 << 64) | (zc_u128)q0;
}

__int128 zc_smod128(uint64_t a0, uint64_t a1, uint64_t b0, uint64_t b1) {
    uint64_t q0, q1, r0, r1;
    zc_sdivmod128(a0, a1, b0, b1, &q0, &q1, &r0, &r1);
    return (zc_s128)((zc_u128)r1 << 64) | (zc_u128)r0;
}

/* Variable-count 128-bit shifts (Sprint 113) - 64-bit halves only: this
 * file is also compiled by zerocc itself for the AOT zero_rt archive, and
 * zerocc's 128-bit shift lowering requires a compile-time-constant count.
 * The count is masked to 127 (C11 6.5.7p3: shift >= width is
 * implementation-defined; every real target masks). */
static void zc_shl128_var(uint64_t lo, uint64_t hi, uint64_t n,
                          uint64_t *o0, uint64_t *o1) {
    n &= 127;
    if (n == 0) { *o0 = lo; *o1 = hi; return; }
    if (n < 64) { *o0 = lo << n; *o1 = (hi << n) | (lo >> (64 - n)); }
    else        { *o0 = 0;        *o1 = lo << (n - 64); }
}
static void zc_shr128_var(uint64_t lo, uint64_t hi, uint64_t n,
                          uint64_t *o0, uint64_t *o1) {
    n &= 127;
    if (n == 0) { *o0 = lo; *o1 = hi; return; }
    if (n < 64) { *o0 = (lo >> n) | (hi << (64 - n)); *o1 = hi >> n; }
    else        { *o0 = hi >> (n - 64);               *o1 = 0; }
}
static void zc_sar128_var(uint64_t lo, uint64_t hi, uint64_t n,
                          uint64_t *o0, uint64_t *o1) {
    n &= 127;
    if (n == 0) { *o0 = lo; *o1 = hi; return; }
    int64_t h = (int64_t)hi;
    if (n < 64) { *o0 = (lo >> n) | (hi << (64 - n)); *o1 = (uint64_t)(h >> n); }
    else        { *o0 = (uint64_t)(h >> (n - 64));    *o1 = (uint64_t)(h >> 63); }
}

unsigned __int128 zc_shl128_v(uint64_t a0, uint64_t a1, uint64_t n) {
    uint64_t o0, o1;
    zc_shl128_var(a0, a1, n, &o0, &o1);
    return (zc_u128)((zc_u128)o1 << 64) | o0;
}
unsigned __int128 zc_shr128_v(uint64_t a0, uint64_t a1, uint64_t n) {
    uint64_t o0, o1;
    zc_shr128_var(a0, a1, n, &o0, &o1);
    return (zc_u128)((zc_u128)o1 << 64) | o0;
}
__int128 zc_sar128_v(uint64_t a0, uint64_t a1, uint64_t n) {
    uint64_t o0, o1;
    zc_sar128_var(a0, a1, n, &o0, &o1);
    return (zc_s128)((zc_u128)o1 << 64) | (zc_u128)o0;
}

#endif /* ZERO_RT_USE_INT128_TYPE */

/* --------------------------------------------------------------------------
 * 64-bit software integer division and modulo helpers.
 * Required on 32-bit architectures (e.g. RISC-V 32) that lack 64-bit hardware
 * divide instructions. Provided under standard libgcc symbol names.
 * -------------------------------------------------------------------------- */
static uint64_t zc_udivmod64(uint64_t u, uint64_t v, uint64_t *rem) {
    if (v == 0) {
        if (rem) *rem = 0;
        return 0;
    }
    uint64_t q = 0, r = 0;
    for (int i = 63; i >= 0; i--) {
        r = (r << 1) | ((u >> i) & 1ULL);
        if (r >= v) {
            r -= v;
            q |= (1ULL << i);
        }
    }
    if (rem) *rem = r;
    return q;
}

/* 64-bit div/mod wrappers under the standard libgcc symbol names.
 *
 * ZeroCC-owned replacements for libgcc's __*di3 on targets without native
 * 64-bit divide (RISC-V 32, AArch32, etc.). Provided for every target so
 * that zero_rt is the single provider of these symbols on the rv32 link
 * line — no external shim or host libgcc is needed.
 *
 * On RISC-V 32 these are referenced by musl's vfprintf (live relocation
 * on __udivdi3, dormant on __divdi3). On 64-bit targets 64-bit div/mod
 * is native and nothing references the libgcc names, but the definitions
 * are harmless and keep zero_rt self-contained. */
uint64_t __udivdi3(uint64_t u, uint64_t v) {
    return zc_udivmod64(u, v, 0);
}

uint64_t __umoddi3(uint64_t u, uint64_t v) {
    uint64_t r = 0;
    zc_udivmod64(u, v, &r);
    return r;
}

int64_t __divdi3(int64_t a, int64_t b) {
    int aneg = a < 0, bneg = b < 0;
    uint64_t ua = aneg ? (uint64_t)-a : (uint64_t)a;
    uint64_t ub = bneg ? (uint64_t)-b : (uint64_t)b;
    uint64_t q = zc_udivmod64(ua, ub, 0);
    return (aneg ^ bneg) ? -(int64_t)q : (int64_t)q;
}

int64_t __moddi3(int64_t a, int64_t b) {
    int aneg = a < 0;
    uint64_t ua = aneg ? (uint64_t)-a : (uint64_t)a;
    uint64_t ub = (b < 0) ? (uint64_t)-b : (uint64_t)b;
    uint64_t r = 0;
    zc_udivmod64(ua, ub, &r);
    return aneg ? -(int64_t)r : (int64_t)r;
}

/* --------------------------------------------------------------------------
 * 64-bit software integer division and modulo helpers for AArch32.
 * These are ZeroCC-owned (NOT libgcc's __divdi3/__udivdi3): the division is
 * implemented here in portable C using 64-bit halves only, so it is fully
 * freestanding and works on ARMv7-A with no external runtime dependency.
 *
 * AAPCS32 64-bit return convention: (r0, r1) = (lo, hi)
 * AAPCS32 64-bit argument convention: (r0, r1) = first 64-bit arg, (r2, r3) = second
 * -------------------------------------------------------------------------- */

/* Signed 64-bit division: returns quotient in (r0, r1) */
int64_t zc_sdiv64(int64_t a, int64_t b) {
    int aneg = a < 0, bneg = b < 0;
    uint64_t ua = aneg ? (uint64_t)-a : (uint64_t)a;
    uint64_t ub = bneg ? (uint64_t)-b : (uint64_t)b;
    uint64_t q = zc_udivmod64(ua, ub, 0);
    return (aneg ^ bneg) ? -(int64_t)q : (int64_t)q;
}

/* Unsigned 64-bit division: returns quotient in (r0, r1) */
uint64_t zc_udiv64(uint64_t a, uint64_t b) {
    return zc_udivmod64(a, b, 0);
}

/* Signed 64-bit modulo: returns remainder in (r0, r1) */
int64_t zc_smod64(int64_t a, int64_t b) {
    int aneg = a < 0;
    uint64_t ua = aneg ? (uint64_t)-a : (uint64_t)a;
    uint64_t ub = (b < 0) ? (uint64_t)-b : (uint64_t)b;
    uint64_t r = 0;
    zc_udivmod64(ua, ub, &r);
    return aneg ? -(int64_t)r : (int64_t)r;
}

/* Unsigned 64-bit modulo: returns remainder in (r0, r1) */
uint64_t zc_umod64(uint64_t a, uint64_t b) {
    uint64_t r = 0;
    zc_udivmod64(a, b, &r);
    return r;
}

/* --------------------------------------------------------------------------
 * 64-bit variable-count shift helpers for AArch32.
 * These are used when the shift count is not known at compile time.
 * AAPCS32 convention: (r0, r1) = 64-bit val, r2 = shift count.
 * Return shifted 64-bit value in (r0, r1).
 * -------------------------------------------------------------------------- */

typedef union {
    uint64_t u64;
    int64_t  s64;
    struct {
        uint32_t lo;
        uint32_t hi;
    } s;
} zc_u64_parts;

uint64_t zc_shl64(uint64_t a, uint32_t n) {
    n &= 63;
    if (n == 0) return a;
    zc_u64_parts p, res;
    p.u64 = a;
    if (n >= 32) {
        res.s.lo = 0;
        res.s.hi = p.s.lo << (n - 32);
    } else {
        res.s.lo = p.s.lo << n;
        res.s.hi = (p.s.hi << n) | (p.s.lo >> (32 - n));
    }
    return res.u64;
}

uint64_t zc_shr64(uint64_t a, uint32_t n) {
    n &= 63;
    if (n == 0) return a;
    zc_u64_parts p, res;
    p.u64 = a;
    if (n >= 32) {
        res.s.hi = 0;
        res.s.lo = p.s.hi >> (n - 32);
    } else {
        res.s.hi = p.s.hi >> n;
        res.s.lo = (p.s.lo >> n) | (p.s.hi << (32 - n));
    }
    return res.u64;
}

int64_t zc_sar64(int64_t a, uint32_t n) {
    n &= 63;
    if (n == 0) return a;
    zc_u64_parts p, res;
    p.s64 = a;
    int32_t shi = (int32_t)p.s.hi;
    if (n >= 32) {
        res.s.hi = (uint32_t)(shi >> 31);
        res.s.lo = (uint32_t)(shi >> (n - 32));
    } else {
        res.s.hi = (uint32_t)(shi >> n);
        res.s.lo = (p.s.lo >> n) | (p.s.hi << (32 - n));
    }
    return res.s64;
}

void zc_shl64_v(uint64_t a_lo, uint64_t a_hi, uint64_t n, uint64_t *o0, uint64_t *o1) {
    (void)a_lo; (void)a_hi; (void)n; (void)o0; (void)o1;
}
void zc_shr64_v(uint64_t a_lo, uint64_t a_hi, uint64_t n, uint64_t *o0, uint64_t *o1) {
    (void)a_lo; (void)a_hi; (void)n; (void)o0; (void)o1;
}
void zc_sar64_v(uint64_t a_lo, uint64_t a_hi, uint64_t n, uint64_t *o0, uint64_t *o1) {
    (void)a_lo; (void)a_hi; (void)n; (void)o0; (void)o1;
}


/* Sprint 1001: exact builtin overflow arithmetic on every target
 * (was x86-64 only, matching the lowering gate). */
#if !defined(_WIN32)
/* Exact builtin overflow arithmetic. Operands arrive as four little-endian
 * two's-complement words with independently selected signedness. Compute
 * sign and magnitude in enough words for two full-width operands, compare
 * to the destination bound, then return the low 128 bits in two's complement.
 * All arithmetic is on ordinary unsigned words, including when built by
 * ZeroCC for the companion runtime. */
static void zc_checked128_negate(uint32_t *words) {
    uint64_t carry = 1;
    for (unsigned i = 0; i < 4; i++) {
        uint64_t v = (uint64_t)(~words[i]) + carry;
        words[i] = (uint32_t)v;
        carry = v >> 32;
    }
}

static int zc_checked128_compare(const uint32_t *a, const uint32_t *b, int words) {
    for (int i = words - 1; i >= 0; i--) {
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    }
    return 0;
}


/* Separate function: inlining this loop beside the add/sub branch
 * miscompiles on RISC-V32 (mag[1] corrupted; register allocation
 * across the branches). Sprint 1001. */
static void zc_checked128_mul(const uint32_t *aw, const uint32_t *bw, uint32_t *mag) {
    for (unsigned i = 0; i < 4; i++) {
        uint64_t carry = 0;
        for (unsigned j = 0; j < 4; j++) {
            uint64_t v = (uint64_t)aw[i] * bw[j] + mag[i + j] + carry;
            mag[i + j] = (uint32_t)v;
            carry = v >> 32;
        }
        mag[i + 4] = (uint32_t)carry;
    }
}

uint32_t zc_checked_overflow128(const uint32_t *a, const uint32_t *b,
                               uint32_t flags, uint32_t *out) {
    uint32_t aw[4], bw[4], mag[8], bound[8];
    for (unsigned i = 0; i < 4; i++) { aw[i] = a[i]; bw[i] = b[i]; }
    for (unsigned i = 0; i < 8; i++) { mag[i] = 0; bound[i] = 0; }
    unsigned an = !(flags & 4) && (aw[3] >> 31);
    unsigned bn = !(flags & 8) && (bw[3] >> 31);
    if (an) zc_checked128_negate(aw);
    if (bn) zc_checked128_negate(bw);
    unsigned op = flags & 3, negative;
    if (op == 2) {
        negative = an ^ bn;
        zc_checked128_mul(aw, bw, mag);
    } else {
        if (op == 1) bn ^= 1;
        if (an == bn) {
            uint64_t carry = 0;
            negative = an;
            for (unsigned i = 0; i < 4; i++) {
                uint64_t v = (uint64_t)aw[i] + bw[i] + carry;
                mag[i] = (uint32_t)v;
                carry = v >> 32;
            }
            mag[4] = (uint32_t)carry;
        } else {
            int b_is_larger = zc_checked128_compare(aw, bw, 4) < 0;
            uint32_t *hi = b_is_larger ? bw : aw, *lo = b_is_larger ? aw : bw;
            uint64_t borrow = 0;
            negative = b_is_larger ? bn : an;
            for (unsigned i = 0; i < 4; i++) {
                uint64_t v = (uint64_t)lo[i] + borrow;
                mag[i] = (uint32_t)((uint64_t)hi[i] - v);
                borrow = (uint64_t)hi[i] < v;
            }
        }
    }
    uint32_t nonzero = 0;
    for (unsigned i = 0; i < 8; i++) nonzero |= mag[i];
    if (!nonzero) negative = 0;
    unsigned dest_signed = (flags >> 4) & 1, bits = flags >> 5;
    if (dest_signed && negative) {
        unsigned k = bits - 1;
        bound[k / 32] = (uint32_t)1 << (k % 32);
    } else {
        unsigned k = bits - dest_signed;
        for (unsigned i = 0; i < k / 32; i++) bound[i] = UINT32_MAX;
        if (k % 32) bound[k / 32] = ((uint32_t)1 << (k % 32)) - 1;
    }
    unsigned overflow = (!dest_signed && negative) || zc_checked128_compare(mag, bound, 8) > 0;
    if (negative) zc_checked128_negate(mag);
    for (unsigned i = 0; i < 4; i++) out[i] = mag[i];
    return overflow;
}
#endif
