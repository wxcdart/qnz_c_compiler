/* Sprint 342: a conditional select (x > y ? x : y) over 8/16-bit elements was
 * auto-vectorized at -O3 with dword compares: 8 or 16 lanes were loaded but only
 * 4 compared. opt_sweep runs this at -O0..-O3; every level must print the same. */
#include <stdio.h>

#define N 64
static short sa[N], sb[N], sr[N];
static signed char ca[N], cb[N], cr[N];
static unsigned short ua[N], ub[N], ur[N];

__attribute__((noinline)) static void max16(void) {
    for (int i = 0; i < N; i++) sr[i] = (sa[i] > sb[i]) ? sa[i] : sb[i];
}
__attribute__((noinline)) static void min8(void) {
    for (int i = 0; i < N; i++) cr[i] = (ca[i] < cb[i]) ? ca[i] : cb[i];
}
__attribute__((noinline)) static void maxu16(void) {
    for (int i = 0; i < N; i++) ur[i] = (ua[i] > ub[i]) ? ua[i] : ub[i];
}

int main(void) {
    for (int i = 0; i < N; i++) {
        sa[i] = (short)(i * 37 - 900); sb[i] = (short)(700 - i * 41);
        ca[i] = (signed char)(i * 7 - 100); cb[i] = (signed char)(90 - i * 5);
        ua[i] = (unsigned short)(i * 1031 + 60000); ub[i] = (unsigned short)(i * 977 + 7);
    }
    max16(); min8(); maxu16();
    int bad = 0;
    for (int i = 0; i < N; i++) {
        short e1 = sa[i] > sb[i] ? sa[i] : sb[i];
        signed char e2 = ca[i] < cb[i] ? ca[i] : cb[i];
        unsigned short e3 = ua[i] > ub[i] ? ua[i] : ub[i];
        if (sr[i] != e1 || cr[i] != e2 || ur[i] != e3) bad++;
    }
    printf("bad=%d\n", bad);
    return bad != 0;
}
