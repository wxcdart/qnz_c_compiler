/* __int128 in boolean and ternary contexts:
 *  - a bare __int128 operand of && / || is nonzero iff EITHER half is
 *    nonzero; the logical handlers tested only the low temp and left
 *    last_expr_is_128 set on their plain-int result (the type-tag
 *    checker flagged this while compiling zero_rt's soft_quad.c /
 *    soft_decimal.c, e.g. (sig & 1) inside a condition in
 *    tf_round_pack and (c & 1) in dec_pack_bn).
 *  - a ternary with __int128 arms must move the full 128-bit arm
 *    value into the result; the generic path used a 64-bit mov_reg
 *    and dropped the high half (e.g. src ? src->coef : 0 in
 *    soft_decimal.c's dec_make_nan).
 *  - a bare __int128 ternary condition tests both halves.
 *
 * Self-checking: prints FAIL <line> and exits 1 on the first mismatch,
 * otherwise prints PASS. */
#include <stdio.h>

static int fails = 0;
#define CHK(cond, ...) do { if (!(cond)) { \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); \
    fails = 1; return 1; } } while (0)

typedef unsigned __int128 u128;
struct V { u128 coef; int tag; };

static u128 pick(struct V *src, int c) { return c ? src->coef : 0; }

int main(void) {
    u128 hi_only = (u128)1 << 100;   /* low half zero, high half nonzero */
    u128 lo_only = 5;
    u128 zero = 0;

    CHK((hi_only && 1) == 1, "hi_only && 1");
    CHK((0 || hi_only) == 1, "0 || hi_only");
    CHK((lo_only && hi_only) == 1, "lo_only && hi_only");
    CHK((zero && hi_only) == 0, "zero && hi_only");
    CHK((zero || zero) == 0, "zero || zero");
    CHK((hi_only || zero) == 1, "hi_only || zero");
    /* an arith-128 expression as the condition (the soft_* shape) */
    u128 sig = ((u128)3 << 64) | 1;
    CHK((1 && (sig & 1)) == 1, "sig & 1 set");
    sig = ((u128)3 << 64);
    CHK((1 && (sig & 1)) == 0, "sig & 1 clear");
    CHK((0 || (sig & ~(u128)0)) == 1, "sig as || operand");

    /* ternary condition on both halves */
    CHK((hi_only ? 5 : 6) == 5, "hi_only ? :");
    CHK((zero ? 5 : 6) == 6, "zero ? :");

    /* ternary result keeps the high half of either arm */
    struct V v; v.coef = ((u128)0xAB << 64) | 0x1234; v.tag = 1;
    u128 a = pick(&v, 1);
    CHK(a == v.coef, "pick then hi=%llx", (unsigned long long)(a >> 64));
    u128 b = pick(&v, 0);
    CHK(b == 0, "pick else");
    u128 d = 0 ? (u128)7 : (((u128)9 << 64) | 3);
    CHK(d == (((u128)9 << 64) | 3), "tern else hi=%llx", (unsigned long long)(d >> 64));
    u128 e = 1 ? (u128)7 : (((u128)9 << 64) | 3);
    CHK(e == 7, "tern then");
    /* mixed arms: int arm widens to the 128 result type */
    u128 m = 1 ? -1 : (u128)0;
    CHK(m == (u128)-1, "tern widen -1 hi=%llx", (unsigned long long)(m >> 64));
    printf("PASS\n");
    return 0;
}
