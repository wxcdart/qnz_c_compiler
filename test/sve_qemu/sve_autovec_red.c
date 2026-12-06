/* Auto-vectorized reductions under -msve -O3 (Sprint 319): constant-trip sums of int,
 * float and double arrays with tails, checked against closed forms. Before the fix the
 * vectorizer's reduction indices drifted by the inserted WHILELT/CNT, so the load and the
 * add were dropped, and the final horizontal add only covered 128 bits. */
#include <stdint.h>
static int32_t ia[1024];
static float fa[1024];
static double da[1024];
static int fails;
#define CHECK(c) do { if (!(c)) fails++; } while (0)

#define ISUM(NAME, N) static int32_t NAME(void) { int32_t s = 0; for (int i = 0; i < N; i++) s += ia[i]; return s; }
#define FSUM(NAME, N) static float NAME(void) { float s = 0; for (int i = 0; i < N; i++) s += fa[i]; return s; }
#define DSUM(NAME, N) static double NAME(void) { double s = 0; for (int i = 0; i < N; i++) s += da[i]; return s; }
ISUM(is1, 1) ISUM(is3, 3) ISUM(is4, 4) ISUM(is5, 5) ISUM(is17, 17) ISUM(is103, 103) ISUM(is1000, 1000)
FSUM(fs3, 3) FSUM(fs17, 17) FSUM(fs103, 103) FSUM(fs1000, 1000)
DSUM(ds3, 3) DSUM(ds17, 17) DSUM(ds103, 103)

int main(void) {
    for (int i = 0; i < 1024; i++) { ia[i] = i + 1; fa[i] = (float)(i + 1); da[i] = (double)(i + 1); }
    CHECK(is1() == 1);
    CHECK(is3() == 6);
    CHECK(is4() == 10);
    CHECK(is5() == 15);
    CHECK(is17() == 153);
    CHECK(is103() == 5356);
    CHECK(is1000() == 500500);
    CHECK(fs3() == 6.0f);
    CHECK(fs17() == 153.0f);
    CHECK(fs103() == 5356.0f);
    CHECK(fs1000() == 500500.0f);
    CHECK(ds3() == 6.0);
    CHECK(ds17() == 153.0);
    CHECK(ds103() == 5356.0);
    return fails > 100 ? 100 : fails;
}
