#include <stdio.h>
#include <stdint.h>

__attribute__((noinline))
static uint64_t shl_4th_arg(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    uint64_t x = a + b + c;
    x <<= d;
    uint64_t y = d << (d & 3);
    return x + y;
}

__attribute__((noinline))
static uint64_t shr_4th_arg(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    uint64_t x = (a << 20) + b + c;
    x >>= d;
    uint64_t y = (d * 17) >> (d & 3);
    return x + y;
}

__attribute__((noinline))
static int64_t sar_4th_arg(int64_t a, int64_t b, int64_t c, int64_t d) {
    int64_t x = -(a + b + c) * 1024;
    x >>= d;
    int64_t y = (-d * 17) >> (d & 3);
    return x + y;
}

__attribute__((noinline))
static uint64_t high_pressure_shifts(uint64_t v0, uint64_t v1, uint64_t v2,
                                     uint64_t v3, uint64_t v4, uint64_t v5) {
    uint64_t r0 = v0 << (v3 & 7);
    uint64_t r1 = v1 << (v4 & 7);
    uint64_t r2 = v2 >> (v5 & 7);
    uint64_t r3 = v3 << (v3 & 3);
    uint64_t r4 = v4 >> (v3 & 3);
    int64_t  r5 = (-(int64_t)(v5 + 100)) >> (v3 & 3);
    v3 <<= (v0 & 3);
    v4 >>= (v1 & 3);
    return r0 + r1 + r2 + r3 + r4 + (uint64_t)r5 + v3 + v4;
}

int main(void) {
    uint64_t a = shl_4th_arg(1, 2, 3, 5);
    uint64_t b = shr_4th_arg(10, 20, 30, 4);
    int64_t  c = sar_4th_arg(3, 4, 5, 3);
    uint64_t d = high_pressure_shifts(7, 11, 256, 5, 99, 13);
    printf("%llu %llu %lld %llu\n",
           (unsigned long long)a,
           (unsigned long long)b,
           (long long)c,
           (unsigned long long)d);
    return 0;
}
