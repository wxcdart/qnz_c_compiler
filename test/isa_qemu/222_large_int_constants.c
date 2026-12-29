/* Sprint 1393: types of integer constants of 2^31 and above. */
#include <stdio.h>
#include <limits.h>
#include <stdint.h>
long long g1 = 4294967295; long long g2 = -2147483648; int g3 = -2147483648; unsigned g4 = 4294967295;
#define T(e) printf(" %d", (int)(e))
static void cmp(void) {
    volatile int i = -1; volatile long l = -1; volatile short s = -1; volatile unsigned char uc = 255;
    printf("eq"); T(i == 0xffffffffu); T(i == 0xffffffff); T(i == 4294967295u); T(i == 4294967295); T(i == 0xffffffffUL); T(i == 4294967295L); T(i == 0xffffffffL); T(l == 0xffffffffu); T(s == 0xffffffffu); T(i == UINT32_MAX); puts("");
    printf("rel"); T(i < 3000000000u); T(i < 3000000000); T(i < 0xb2d05e00); T(i > 0x80000000u); T(i < 2147483648); T(i < 0x80000000); puts("");
    printf("ar"); T((i + 0x80000000u) > 0); T(sizeof(i + 0x80000000u)); T(sizeof(i + 2147483648)); T(sizeof(i + 0x80000000)); T(sizeof(i + 1L)); T(sizeof(1 ? i : 3000000000u)); printf(" %llu", (unsigned long long)(i + 0x80000000u)); printf(" %lld", (long long)(i + 3000000000)); printf(" %u", 0xfffffffeu / 3); printf(" %d", i / 2147483648u); printf(" %d", (int)((unsigned)i >> 4)); printf(" %lld", (long long)(uint32_t)0 - 3000000000u); puts("");
    printf("lg"); T(3000000000u > i); T(0xffffffffu == i); T((i & 0xffffffffu) == 0xffffffffu); T((uc | 0xffffff00u) == 0xffffffffu); T(i != 0xffffffffu); puts("");
    switch (i) { case 0xffffffffu: puts("sw ok"); break; default: puts("sw bad"); }
}
int main(void) {
    cmp();
    printf("%lld %lld %d %u\n", g1, g2, g3, g4);
    int m = INT_MIN; printf("%d %d %d %d\n", m == -2147483648, m < 2147483648, -1 < 2147483648, -1 < 0x80000000);
    long long a = -2147483648, b = 3000000000 * 2; unsigned u = 4000000000; printf("%lld %lld %u %d\n", a, b, u, (int)sizeof(-2147483648));
    int x = 0; if (-2147483648 < x) x = 1; printf("%d %d %d\n", x, (int)(2147483648 >> 31), (int)(-4294967295 / 3));
    return 0;
}
