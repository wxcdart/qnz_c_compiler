/* __int128 ++/--: the step must carry/borrow into the high half.
 * The generic inc/dec lowering added the step with a 64-bit add on
 * the low temp only, so x++ on a local with low half 2^64-1 lost the
 * carry (and last_expr_is_128 was never set, which the type-tag
 * checker flagged while compiling zero_rt's soft_quad.c: sig++ in
 * tf_round_pack). Covers locals, globals, members and subscripts,
 * prefix and postfix.
 *
 * Self-checking: prints FAIL <line> and exits 1 on the first mismatch,
 * otherwise prints PASS.
 *
 * Note: the array below is filled by assignment, not a brace
 * initializer - brace-initialized __int128 array elements lose their
 * high half in the initializer walker (a separate pre-existing bug,
 * reproduced on pristine ef0dac29 for both file-scope and local
 * arrays; scalar __int128 initializers are fine). */
#include <stdio.h>

static int fails = 0;
#define CHK(cond, ...) do { if (!(cond)) { \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); \
    fails = 1; return 1; } } while (0)

typedef unsigned __int128 u128;
typedef __int128 i128;

static u128 g = (u128)0xFFFFFFFFFFFFFFFFULL;   /* lo all ones, hi 0 */
static u128 arr[2];
struct S { u128 v; int n; };

int main(void) {
    /* local ++ with carry into the high half */
    u128 sig = (u128)0xFFFFFFFFFFFFFFFFULL;
    sig++;
    CHK(sig == ((u128)1 << 64), "sig++ hi=%llx", (unsigned long long)(sig >> 64));
    /* local -- with borrow from the high half */
    u128 b = (u128)1 << 64;
    b--;
    CHK(b == (u128)0xFFFFFFFFFFFFFFFFULL, "b-- lo=%llx", (unsigned long long)b);
    /* postfix yields the old value, prefix the new one */
    u128 p = (u128)0xFFFFFFFFFFFFFFFFULL;
    u128 old = p++;
    CHK(old == (u128)0xFFFFFFFFFFFFFFFFULL && p == ((u128)1 << 64), "postfix");
    u128 q = (u128)0xFFFFFFFFFFFFFFFFULL;
    u128 nw = ++q;
    CHK(nw == ((u128)1 << 64) && q == nw, "prefix");
    /* signed: -1++ == 0, 0-- == -1 (full-width wrap) */
    i128 s = -1;
    s++;
    CHK(s == 0, "i128 -1++ = %llx", (unsigned long long)s);
    i128 t = 0;
    t--;
    CHK(t == -1, "i128 0-- = %llx", (unsigned long long)t);
    /* global */
    g++;
    CHK(g == ((u128)1 << 64), "g++ hi=%llx", (unsigned long long)(g >> 64));
    /* subscript */
    arr[0] = (u128)0xFFFFFFFFFFFFFFFFULL;
    arr[1] = (u128)3 << 64;
    arr[0]++;
    CHK(arr[0] == ((u128)1 << 64), "arr[0]++ hi=%llx", (unsigned long long)(arr[0] >> 64));
    arr[1]--;
    CHK(arr[1] == (((u128)3 << 64) - 1), "arr[1]-- lo=%llx", (unsigned long long)arr[1]);
    /* member */
    struct S st = { (u128)0xFFFFFFFFFFFFFFFFULL, 7 };
    st.v++;
    CHK(st.v == ((u128)1 << 64) && st.n == 7, "member++ hi=%llx", (unsigned long long)(st.v >> 64));
    printf("PASS\n");
    return 0;
}
