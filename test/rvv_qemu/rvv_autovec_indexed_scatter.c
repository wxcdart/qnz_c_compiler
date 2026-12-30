/* Sprint 1418: scalable indexed scatter SIGILLed under -mrvv.
 * The transform passed elem_size bytes as OP_RVV_VSUXEI imm, which
 * the emitters read as an esz code: 4 selected vsuxei64 under an
 * e32 vtype (odd index register, illegal EMUL group), and the
 * element indices were never scaled to the byte offsets
 * vluxei/vsuxei take. imm is now the esz code with bit 4 marking
 * element indices the emitters scale via vsll.vi into v31; the
 * explicit __riscv_vsuxei* byte-offset path keeps the bit clear.
 * Runs -O0..-O3, with/without -mrvv, VLEN 128/256/512. */
#include <stdio.h>
#include <stdint.h>

static int fails;
#define CK(c) do { if (!(c)) { fails++; printf("FAIL %d\n", __LINE__); } } while (0)

static int32_t a[256], o[256], idx[256];
static uint32_t ua[256], uo[256];
/* File-scope model arrays: a static local array here tripped a
 * pre-existing generic miscompile (also on x86-64 -O0, base
 * 6eb7db67) unrelated to RVV scatter; recorded as a residual. */
static int32_t want[256];
static uint32_t uwant[256];

__attribute__((noinline)) static void scatter_rt(int n) {
    for (int i = 0; i < n; i++) o[idx[i]] = a[i] + 2;
}
__attribute__((noinline)) static void scatter_fixed(void) {
    for (int i = 0; i < 64; i++) o[idx[i]] = a[i] + 2;
}
__attribute__((noinline)) static void scatter_ptr(int32_t *o_, const int32_t *a_,
                                                  const int32_t *ix, int n) {
    for (int i = 0; i < n; i++) o_[ix[i]] = a_[i] * 3 + 1;
}
__attribute__((noinline)) static void scatter_u32(int n) {
    for (int i = 0; i < n; i++) uo[idx[i]] = ua[i] + 2;
}
__attribute__((noinline)) static void scatter_const(int n) {
    for (int i = 0; i < n; i++) o[idx[i]] = 7;
}
__attribute__((noinline)) static void gather_rt(int n) {
    for (int i = 0; i < n; i++) o[i] = a[idx[i]] + 1;
}

int main(void) {
    for (int i = 0; i < 256; i++) {
        a[i] = i * 37 - 4000;
        ua[i] = (uint32_t)i;
        idx[i] = (i * 37) % 64;
    }
    static const int sizes[] = {0, 1, 3, 4, 5, 16, 17, 64, 65};
    for (unsigned s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
        int n = sizes[s];
        for (int i = 0; i < 256; i++) { o[i] = -99; uo[i] = 99; }
        scatter_rt(n);
        /* idx is a permutation of 0..63, so last writer per slot is
         * the largest i < n with that index; check via scalar model. */
        {
            for (int i = 0; i < 256; i++) want[i] = -99;
            for (int i = 0; i < n; i++) want[idx[i]] = a[i] + 2;
            for (int i = 0; i < 64; i++) CK(o[i] == want[i]);
        }
        scatter_u32(n);
        {
            for (int i = 0; i < 256; i++) uwant[i] = 99;
            for (int i = 0; i < n; i++) uwant[idx[i]] = ua[i] + 2;
            for (int i = 0; i < 64; i++) CK(uo[i] == uwant[i]);
        }
        gather_rt(n);
        for (int i = 0; i < n; i++) CK(o[i] == a[idx[i]] + 1);
    }
    for (int i = 0; i < 256; i++) o[i] = -99;
    scatter_fixed();
    for (int i = 0; i < 64; i++) CK(o[idx[i]] == a[i] + 2);
    scatter_ptr(o, a, idx, 64);
    for (int i = 0; i < 64; i++) CK(o[idx[i]] == a[i] * 3 + 1);
    scatter_const(64);
    for (int i = 0; i < 64; i++) CK(o[i] == 7);
    if (fails) printf("rvv_autovec_indexed_scatter: %d fails\n", fails);
    return fails ? 1 : 0;
}
