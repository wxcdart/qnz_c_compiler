/* Sprint 624: outer-loop vectorization and cost-model guards.
 * Perfectly nested countable loops collapse and vectorize at -O2/-O3,
 * including float nests (sNaN diamond in the inner body), sibling
 * nests, and constant-offset indices. Counter final values read after
 * the nest refuse the collapse (the flat counter ends at N*M).
 * Known-trip gather/reduction loops below the cost thresholds stay
 * scalar; correctness is the scalar model on every target -O0..-O3. */
#include <stdio.h>

static float fa[1024], fb[1024], fo[1024];
static double da[512], db[512], do_[512];
static int ia[1024], ib[1024], io[1024], idx[1024];

__attribute__((noinline)) static void nest_float(void) {
    for (int i = 0; i < 64; i++)
        for (int j = 0; j < 3; j++)
            fo[i * 3 + j] = fa[i * 3 + j] + fb[i * 3 + j];
}
__attribute__((noinline)) static void nest_double(void) {
    for (int i = 0; i < 64; i++)
        for (int j = 0; j < 3; j++)
            do_[i * 3 + j] = da[i * 3 + j] + db[i * 3 + j];
}
__attribute__((noinline)) static void nest_sibling(void) {
    for (int i = 0; i < 64; i++)
        for (int j = 0; j < 3; j++)
            io[i * 3 + j] = ia[i * 3 + j] + ib[i * 3 + j];
    for (int i = 0; i < 64; i++)
        for (int j = 0; j < 5; j++)
            io[400 + i * 5 + j] = ia[400 + i * 5 + j] * 2;
}
__attribute__((noinline)) static int nest_final_values(void) {
    int i, j;
    for (i = 0; i < 64; i++)
        for (j = 0; j < 3; j++)
            io[i * 3 + j] = ia[i * 3 + j] + ib[i * 3 + j];
    return i * 100 + j;
}
__attribute__((noinline)) static void gather_small(void) {
    for (int i = 0; i < 32; i++) fo[i] = fa[idx[i]] + fb[i];
}
__attribute__((noinline)) static void gather_large(void) {
    for (int i = 0; i < 256; i++) fo[i] = fa[idx[i]] + fb[i];
}
__attribute__((noinline)) static float reduce_small(void) {
    float s = 0;
    for (int i = 0; i < 8; i++) s += fa[i];
    return s;
}
__attribute__((noinline)) static float reduce_large(void) {
    float s = 0;
    for (int i = 0; i < 256; i++) s += fa[i];
    return s;
}

int main(void) {
    int fails = 0;
    for (int i = 0; i < 1024; i++) {
        fa[i] = i * 0.5f - 100.0f;
        fb[i] = 1.25f;
        ia[i] = i - 500;
        ib[i] = 7;
        idx[i] = (i * 37) & 1023;
    }
    for (int i = 0; i < 512; i++) { da[i] = i * 0.25 - 10.0; db[i] = 2.5; }

    nest_float();
    for (int i = 0; i < 192; i++)
        if (fo[i] != fa[i] + fb[i]) { printf("FAIL tag=1 i=%d\n", i); fails++; }
    nest_double();
    for (int i = 0; i < 192; i++)
        if (do_[i] != da[i] + db[i]) { printf("FAIL tag=2 i=%d\n", i); fails++; }
    nest_sibling();
    for (int i = 0; i < 192; i++)
        if (io[i] != ia[i] + ib[i]) { printf("FAIL tag=3 i=%d\n", i); fails++; }
    for (int i = 0; i < 320; i++)
        if (io[400 + i] != ia[400 + i] * 2) { printf("FAIL tag=4 i=%d\n", i); fails++; }
    if (nest_final_values() != 6403) { printf("FAIL tag=5\n"); fails++; }
    gather_small();
    for (int i = 0; i < 32; i++)
        if (fo[i] != fa[idx[i]] + fb[i]) { printf("FAIL tag=6 i=%d\n", i); fails++; }
    gather_large();
    for (int i = 0; i < 256; i++)
        if (fo[i] != fa[idx[i]] + fb[i]) { printf("FAIL tag=7 i=%d\n", i); fails++; }
    float expect8 = 0, expect256 = 0;
    for (int i = 0; i < 8; i++) expect8 += fa[i];
    for (int i = 0; i < 256; i++) expect256 += fa[i];
    if (reduce_small() != expect8) { printf("FAIL tag=8\n"); fails++; }
    float got256 = reduce_large();
    float diff = got256 - expect256;
    if (diff < 0) diff = -diff;
    if (diff > 1.0f) { printf("FAIL tag=9\n"); fails++; }

    if (fails) {
        printf("84_vec_outer_cost: %d failures\n", fails);
        return 1;
    }
    printf("84_vec_outer_cost: ok\n");
    return 0;
}
