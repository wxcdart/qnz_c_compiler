/* Predicate logic builtins (Sprint 317): svand_b_z, svorr_b_z, sveor_b_z, svnot_b_z.
 * Self-checking under qemu-user, at any vector length. */
#include <arm_sve.h>
#include <stdint.h>
#include <stdio.h>
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void lanes(svbool_t p, int *m, int n) {
    int32_t b[64], o[64];
    for (int i = 0; i < 64; i++) { b[i] = 1; o[i] = 0; }
    svst1_s32(p, o, svld1_s32(svptrue_b32(), b));
    for (int i = 0; i < n; i++) m[i] = o[i];
}

int main(void) {
    int n = (int)svcntw(), m[64];
    svbool_t all = svptrue_b32();
    svbool_t a = svwhilelt_b32(0, 3);          /* lanes 0..2 */
    svbool_t gt = svcmpgt_s32(all, svdup_n_s32(5), svdup_n_s32(1));
    int32_t idx[64];
    for (int i = 0; i < 64; i++) idx[i] = i;
    svbool_t odd = svcmpgt_s32(all, svld1_s32(all, idx), svdup_n_s32(1)); /* lanes 2.. */
    svbool_t r;
    r = svand_b_z(all, a, odd); lanes(r, m, n);
    for (int i = 0; i < n; i++) CHECK(m[i] == (i == 2));
    r = svorr_b_z(all, a, odd); lanes(r, m, n);
    for (int i = 0; i < n; i++) CHECK(m[i] == 1);
    r = sveor_b_z(all, a, odd); lanes(r, m, n);
    for (int i = 0; i < n; i++) CHECK(m[i] == (i != 2));
    r = svnot_b_z(all, a); lanes(r, m, n);
    for (int i = 0; i < n; i++) CHECK(m[i] == (i >= 3));
    /* the governing predicate zeroes inactive lanes */
    svbool_t two = svwhilelt_b32(0, 2);
    r = svorr_b_z(two, a, odd); lanes(r, m, n);
    for (int i = 0; i < n; i++) CHECK(m[i] == (i < 2));
    r = svnot_b_z(a, two); lanes(r, m, n);
    for (int i = 0; i < n; i++) CHECK(m[i] == (i == 2));
    CHECK(svaddv_s32(svand_b_z(all, a, two), svld1_s32(all, idx)) == 1);
    (void)gt;
    if (fails) return 1;
    printf("SVE predicate logic: all ok\n");
    return 0;
}
