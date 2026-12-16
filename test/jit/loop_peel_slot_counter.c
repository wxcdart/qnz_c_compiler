/* Sprint 643: a scratch temp shared by the header reload and latch ADD
 * is not the loop-carried stack slot. Row zero used to run twice at O3. */
#include <stdio.h>

static double a[9][17];

__attribute__((noinline)) double row_sum(int n) {
    double s = 7.0;
    for (int i = 0; i < 9; ++i)
        for (int k = 0; k < n; ++k) s += a[i][k];
    return s;
}

int main(void) {
    for (int i = 0; i < 9; ++i)
        for (int k = 0; k < 3; ++k) a[i][k] = i + 2 * k;
    double zero = row_sum(0), negative = row_sum(-1);
    double one = row_sum(1), three = row_sum(3);
    if (zero != 7.0 || negative != 7.0 || one != 43.0 || three != 169.0) {
        printf("bounds 0/-1/1/3: %.1f %.1f %.1f %.1f\n", zero, negative, one, three);
        return 1;
    }
    puts("ok=1");
    return 0;
}
