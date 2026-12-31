/* Sprint 1499: Win64 returns a 32-byte vector through the hidden pointer, and
 * a function with stack parameters must not realign its frame for _Alignas(32).
 * Other targets run the same code under their own convention. */
#include <stdio.h>

#if defined(__x86_64__)
#define ABI __attribute__((ms_abi, noinline))
#else
#define ABI __attribute__((noinline))
#endif

typedef int v8si __attribute__((vector_size(32)));

static int sum(v8si v) {
    int s = 0;
    for (int i = 0; i < 8; i++) s = s * 3 + v[i];
    return s;
}

ABI static v8si pick(v8si *p) { return *p; }

ABI static int late(int a, int b, int c, int d, v8si v, int y) {
    return (a + b + c + d) * 100000 + sum(v) + y;
}

ABI static int aligned(int a, int b, int c, int d, int e, int y) {
    _Alignas(32) volatile int buf[8];
    buf[7] = e;
    return (a + b + c + d) * 1000 + buf[7] * 100 + y;
}

int main(void) {
    v8si a = {1, 2, 3, 4, 5, 6, 7, 8};
    v8si r = pick(&a);
    printf("%d %d %d\n", sum(r), late(1, 2, 3, 4, a, 5), aligned(1, 2, 3, 4, 5, 6));
    return 0;
}
