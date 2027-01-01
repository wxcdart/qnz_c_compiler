/* isa-ref-std: gnu17 */
/* The 1.0 + 3*2^-24 tie expects 0x3f800002: ties go to the even mantissa. */
/* test_knr_float.c — Minimal C99 K&R float parameter regression test.
 *
 * Zero libc dependencies (<stdint.h> only). Valid C99 (K&R definitions were
 * removed in C23, so pass -std=c99; add -Wno-deprecated-non-prototype on
 * newer Clang reference builds).
 *
 * Modes:
 *   (default)       single-TU caller + callee
 *   -DBUILD_CALLER  emit g_report, knr_float_run(), main(), and extern decls
 *   -DBUILD_CALLEE  emit extern g_report and K&R callee definitions only
 *
 * Optional flags:
 *   -DKNR_MAX_FAILS=N  stored failure capacity (default 24)
 *   -DNO_MAIN          omit main() (call knr_float_run() from startup)
 *   -DNOINLINE=        override attribute under strict -pedantic-errors
 */

#include <stdint.h>

#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#error "IEEE-754 bit-pattern checks assume little-endian layout."
#endif

#ifndef NOINLINE
#if defined(__GNUC__) || defined(__clang__) || defined(__ZEROCC__)
#define NOINLINE __attribute__((noinline))
#else
#define NOINLINE
#endif
#endif

#ifndef KNR_MAX_FAILS
#define KNR_MAX_FAILS 24u
#endif

#define KNR_MAGIC 0x4b4e5246u /* "KNRF" */

/* tc IDs:
 *  1 = unprototyped single K&R float (+0.0f, -0.0f, 1.0f+2^-23)
 *  2 = double passed to unprototyped K&R float (rounding-tie narrowing)
 *  3 = int / float / int interleaving (AAPCS32 soft-float r1-skip, no backfill)
 *  4 = float / float (AAPCS32 hard-float d0/d1 placement, not s0/s1)
 *  5 = float / double / float (hard-float d0/d1/d2, no s1 backfill)
 *  6 = matching double prototype paired with K&R float def (float + double args)
 *
 * part codes:
 *  0 = narrowed float bits (or int / double lo word)
 *  1 = sizeof(x) == 4 check (or double hi word on tc5 arg 1)
 *  2 = 4-byte storage guard word intact (catches 8-byte write/copy)
 */
struct knr_fail {
    uint8_t  tc;
    uint8_t  arg;
    uint8_t  part;
    uint8_t  pad;
    uint32_t exp;
    uint32_t got;
};

struct knr_report {
    uint32_t magic;
    uint32_t done;
    uint32_t total_checks;
    uint32_t fail_count;
    uint32_t first_fail_packed; /* (tc<<24) | (arg<<16) | (part<<8) | (got&0xff) */
    struct knr_fail fails[KNR_MAX_FAILS];
};

#ifdef BUILD_CALLEE
extern volatile struct knr_report g_report;
#else
volatile struct knr_report g_report;
#endif

#if defined(BUILD_CALLER) || defined(BUILD_CALLEE)
#define CALLEE_LINK
#else
#define CALLEE_LINK static
#endif

/* Fixed tags used across caller and callee for exact-signature cases (tc3-tc5). */
#define TAG_I0        0x11000101
#define TAG_I1        0x11000202
#define F_PZ_BITS     0x00000000u /* +0.0f */
#define F_NZ_BITS     0x80000000u /* -0.0f */
#define F_A_BITS      0x3f800001u /* 1.0f + 2^-23 (double lo = 0x20000000u) */
#define F_C_BITS      0x40400003u /* 3.0f + 3*2^-22 (double lo = 0x60000000u) */
#define D_TAG_LO      0xd1025a02u /* normal finite double (~8.00516), all bytes nz */
#define D_TAG_HI      0x402002a5u
#define GUARD_WORD    0xcafebabeu

/* Volatile byte loop prevents -O2/-O3 from synthesizing libc memcpy calls. */
static NOINLINE void copy_bytes(void *dst, const void *src, uint32_t n) {
    volatile unsigned char *d = (volatile unsigned char *)dst;
    const volatile unsigned char *s = (const volatile unsigned char *)src;
    uint32_t i;
    for (i = 0u; i < n; i++) {
        d[i] = s[i];
    }
}

#ifndef BUILD_CALLEE
/* Write via pointer so non-K&R FP return ABI cannot affect caller setup. */
static NOINLINE void mk_f32(volatile float *out, uint32_t bits) {
    float f;
    copy_bytes(&f, &bits, 4u);
    *out = f;
}

static NOINLINE void mk_f64(volatile double *out, uint32_t lo, uint32_t hi) {
    uint32_t w[2];
    double d;
    w[0] = lo;
    w[1] = hi;
    copy_bytes(&d, w, 8u);
    *out = d;
}
#endif /* !BUILD_CALLEE */

#ifndef BUILD_CALLER
static NOINLINE void record_fail(uint8_t tc, uint8_t arg, uint8_t part,
                                 uint32_t exp, uint32_t got) {
    uint32_t idx = g_report.fail_count;
    g_report.fail_count = idx + 1u;
    if (idx == 0u) {
        g_report.first_fail_packed =
            ((uint32_t)tc   << 24) |
            ((uint32_t)arg  << 16) |
            ((uint32_t)part << 8)  |
            (got & 0xffu);
    }
    if (idx < KNR_MAX_FAILS) {
        g_report.fails[idx].tc   = tc;
        g_report.fails[idx].arg  = arg;
        g_report.fails[idx].part = part;
        g_report.fails[idx].pad  = 0u;
        g_report.fails[idx].exp  = exp;
        g_report.fails[idx].got  = got;
    }
}

static void chk_u32(uint8_t tc, uint8_t arg, uint8_t part,
                    uint32_t exp, uint32_t got) {
    g_report.total_checks = g_report.total_checks + 1u;
    if (got != exp) {
        record_fail(tc, arg, part, exp, got);
    }
}

/* Takes &VAR to verify the home slot itself holds a 4-byte narrowed float. */
#define CHECK_KNR_F32(TC, ARG, VAR, EXP_BITS) do {                              \
    uint32_t _sz = (uint32_t)sizeof(VAR);                                       \
    uint32_t _w[2];                                                             \
    _w[0] = 0xdeadbeefu;                                                        \
    _w[1] = GUARD_WORD;                                                         \
    chk_u32((TC), (ARG), 1u, 4u, _sz);                                          \
    copy_bytes(_w, &(VAR), (_sz <= 8u) ? _sz : 8u);                             \
    chk_u32((TC), (ARG), 0u, (EXP_BITS), _w[0]);                                \
    chk_u32((TC), (ARG), 2u, GUARD_WORD, _w[1]);                                \
} while (0)
#endif /* !BUILD_CALLER */

/* ---- Callee declarations / K&R definitions ---- */

#ifdef BUILD_CALLER

extern void knr_one();
extern void knr_tie();
extern void knr_ifi();
extern void knr_ff();
extern void knr_fdf();
extern void knr_proto(double x, unsigned int id, uint32_t exp_bits);

#else /* !BUILD_CALLER */

/* TC1: unprototyped single K&R float parameter */
CALLEE_LINK NOINLINE void knr_one(x, id, exp_bits)
    float x;
    unsigned int id;
    uint32_t exp_bits;
{
    CHECK_KNR_F32(1u, (uint8_t)id, x, exp_bits);
}

/* TC2: double passed to unprototyped K&R float (promoted type is double) */
CALLEE_LINK NOINLINE void knr_tie(x, id, exp_bits)
    float x;
    unsigned int id;
    uint32_t exp_bits;
{
    CHECK_KNR_F32(2u, (uint8_t)id, x, exp_bits);
}

/* TC3: AAPCS32 soft-float: i0->r0, r1 skipped, x->(r2,r3), i1->sp+0.
 *      AAPCS32 hard-float: i0->r0, i1->r1, x->d0. */
CALLEE_LINK NOINLINE void knr_ifi(i0, x, i1)
    int i0;
    float x;
    int i1;
{
    chk_u32(3u, 0u, 0u, (uint32_t)TAG_I0, (uint32_t)i0);
    CHECK_KNR_F32(3u, 1u, x, F_A_BITS);
    chk_u32(3u, 2u, 0u, (uint32_t)TAG_I1, (uint32_t)i1);
}

/* TC4: AAPCS32 hard-float: a->d0, b->d1 (NOT s0/s1).
 *      AAPCS32 soft-float: a->(r0,r1), b->(r2,r3). */
CALLEE_LINK NOINLINE void knr_ff(a, b)
    float a;
    float b;
{
    CHECK_KNR_F32(4u, 0u, a, F_A_BITS);
    CHECK_KNR_F32(4u, 1u, b, F_C_BITS);
}

/* TC5: AAPCS32 hard-float: a->d0, b->d1, c->d2 (no s1 backfill into d0). */
CALLEE_LINK NOINLINE void knr_fdf(a, b, c)
    float a;
    double b;
    float c;
{
    uint32_t bw[2];
    bw[0] = 0u;
    bw[1] = 0u;
    CHECK_KNR_F32(5u, 0u, a, F_A_BITS);
    copy_bytes(bw, &b, 8u);
    chk_u32(5u, 1u, 0u, D_TAG_LO, bw[0]);
    chk_u32(5u, 1u, 1u, D_TAG_HI, bw[1]);
    CHECK_KNR_F32(5u, 2u, c, F_C_BITS);
}

/* TC6: Matching double prototype paired with K&R float def (C99 6.7.5.3p15). */
CALLEE_LINK void knr_proto(double x, unsigned int id, uint32_t exp_bits);
CALLEE_LINK NOINLINE void knr_proto(x, id, exp_bits)
    float x;
    unsigned int id;
    uint32_t exp_bits;
{
    CHECK_KNR_F32(6u, (uint8_t)id, x, exp_bits);
}

#endif /* !BUILD_CALLER */

/* ---- Caller driver ---- */

#ifndef BUILD_CALLEE

uint32_t knr_float_run(void) {
    volatile float  f_pz, f_nz, f_a, f_c;
    volatile double d_nz, d_tie_even, d_tie_odd, d_above_tie, d_neg_tie, d_tag;
    volatile int    i0, i1;
    uint32_t i;

    g_report.magic             = KNR_MAGIC;
    g_report.done              = 0u;
    g_report.total_checks      = 0u;
    g_report.fail_count        = 0u;
    g_report.first_fail_packed = 0u;
    for (i = 0u; i < KNR_MAX_FAILS; i++) {
        g_report.fails[i].tc   = 0u;
        g_report.fails[i].arg  = 0u;
        g_report.fails[i].part = 0u;
        g_report.fails[i].pad  = 0u;
        g_report.fails[i].exp  = 0u;
        g_report.fails[i].got  = 0u;
    }

    mk_f32(&f_pz, F_PZ_BITS);
    mk_f32(&f_nz, F_NZ_BITS);
    mk_f32(&f_a,  F_A_BITS);
    mk_f32(&f_c,  F_C_BITS);

    mk_f64(&d_nz,        0x00000000u, 0x80000000u); /* -0.0 */
    mk_f64(&d_tie_even,  0x10000000u, 0x3ff00000u); /* 1.0 + 2^-24 -> 1.0f */
    mk_f64(&d_tie_odd,   0x30000000u, 0x3ff00000u); /* 1.0 + 3*2^-24 -> 1.0f+2^-22 (even) */
    mk_f64(&d_above_tie, 0x10000001u, 0x3ff00000u); /* 1.0 + 2^-24 + 2^-52 -> up */
    mk_f64(&d_neg_tie,   0x10000000u, 0xbff00000u); /* -(1.0 + 2^-24) -> -1.0f */
    mk_f64(&d_tag,       D_TAG_LO,    D_TAG_HI);

    i0 = TAG_I0;
    i1 = TAG_I1;

    /* TC1: float promoted to double on unprototyped call, narrowed back to float */
    knr_one(f_pz, 0u, F_PZ_BITS);
    knr_one(f_nz, 1u, F_NZ_BITS);
    knr_one(f_a,  2u, F_A_BITS);

    /* TC2: double rounding-tie narrowing to float */
    knr_tie(d_nz,        0u, F_NZ_BITS);   /* -0.0  -> 0x80000000u */
    knr_tie(d_tie_even,  1u, 0x3f800000u); /* tie to even -> down */
    knr_tie(d_tie_odd,   2u, 0x3f800002u); /* tie to even -> up */
    knr_tie(d_above_tie, 3u, 0x3f800001u); /* sticky bit in lo[0] -> up */
    knr_tie(d_neg_tie,   4u, 0xbf800000u); /* negative tie to even -> -1.0f */

    /* TC3: int / float / int interleaving (r1 skip on AAPCS32 soft-float) */
    knr_ifi(i0, f_a, i1);

    /* TC4: d0/d1 placement on AAPCS32 hard-float */
    knr_ff(f_a, f_c);

    /* TC5: d0/d1/d2 placement on AAPCS32 hard-float (no s1 backfill) */
    knr_fdf(f_a, d_tag, f_c);

    /* TC6: matching double prototype paired with K&R float callee */
    knr_proto(f_pz,        0u, F_PZ_BITS);
    knr_proto(f_nz,        1u, F_NZ_BITS);
    knr_proto(f_c,         2u, F_C_BITS);
    knr_proto(d_tie_even,  3u, 0x3f800000u);
    knr_proto(d_tie_odd,   4u, 0x3f800002u);
    knr_proto(d_above_tie, 5u, 0x3f800001u);

    g_report.done = 1u;
    return g_report.fail_count;
}

#ifndef NO_MAIN
int main(void) {
    uint32_t fails = knr_float_run();
    return (int)(fails > 125u ? 125u : fails);
}
#endif

#endif /* !BUILD_CALLEE */
