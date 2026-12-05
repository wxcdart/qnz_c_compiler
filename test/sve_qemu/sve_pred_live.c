/* Two or more live SVE predicates at once (Sprint 315): each consumer must use its own
 * predicate, not whichever one was defined last. Self-checking under qemu-user. */
#include <arm_sve.h>
#include <stdint.h>
#include <stdio.h>
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void) {
    int32_t a[64], b[64], o[64], p[64];
    for (int i = 0; i < 64; i++) { a[i] = i + 1; b[i] = 100 + i; o[i] = -1; p[i] = -1; }
    svbool_t two = svwhilelt_b32(0, 2);
    svbool_t all = svptrue_b32();
    svbool_t none = svpfalse_b();
    svbool_t three = svwhilelt_b32(0, 3);
    int n = (int)svcntw();
    /* store under the first predicate even though later ones were defined after it */
    svst1_s32(two, o, svld1_s32(all, a));
    for (int i = 0; i < n; i++) CHECK(o[i] == (i < 2 ? a[i] : -1));
    svst1_s32(three, p, svld1_s32(three, b));
    for (int i = 0; i < n; i++) CHECK(p[i] == (i < 3 ? b[i] : -1));
    svst1_s32(none, o, svld1_s32(all, b));
    for (int i = 0; i < n; i++) CHECK(o[i] == (i < 2 ? a[i] : -1));
    /* a compare result is a live predicate too */
    svbool_t gt = svcmpgt_s32(all, svld1_s32(all, a), svdup_n_s32(1));
    svbool_t eq = svcmpeq_s32(three, svld1_s32(all, a), svdup_n_s32(2));
    svst1_s32(gt, o, svld1_s32(all, b));
    for (int i = 0; i < n; i++) CHECK(o[i] == (i >= 1 ? b[i] : (i < 2 ? a[i] : -1)));
    for (int i = 0; i < 64; i++) p[i] = -1;
    svst1_s32(eq, p, svld1_s32(all, b));
    for (int i = 0; i < n; i++) CHECK(p[i] == (i == 1 ? b[i] : -1));
    /* reductions under two different predicates */
    CHECK(svaddv_s32(two, svld1_s32(all, a)) == 3);
    CHECK(svaddv_s32(three, svld1_s32(all, a)) == 6);
    CHECK(svaddv_s32(none, svld1_s32(all, a)) == 0);
    if (fails) return 1;
    printf("SVE live predicates: all ok\n");
    return 0;
}
