#include <stdio.h>
#include <stdint.h>

static int64_t g_s64 = -1024;
static int32_t g_s32 = -128;
static int16_t g_s16 = -200;
static int8_t  g_s8  = -40;
static uint64_t g_u64 = (uint64_t)-1024;

struct Pair {
    int64_t s64;
    int32_t s32;
    int16_t s16;
    int8_t  s8;
    uint32_t u32;
};

int main(void) {
    int64_t l64 = -12344;
    int32_t l32 = -512;
    int16_t l16 = -64;
    int8_t  l8  = -16;
    uint64_t lu64 = (uint64_t)-12344;
    uint32_t lu32 = (uint32_t)-512;
    uint16_t lu16 = (uint16_t)-64;
    uint8_t  lu8  = (uint8_t)-16;

    l64 >>= 3;
    l32 >>= 3;
    l16 >>= 2;
    l8  >>= 1;
    lu64 >>= 3;
    lu32 >>= 3;
    lu16 >>= 2;
    lu8  >>= 1;

    g_s64 >>= 4;
    g_s32 >>= 2;
    g_s16 >>= 3;
    g_s8  >>= 2;
    g_u64 >>= 4;

    int32_t arr[2] = {-256, -1024};
    arr[0] >>= 3;
    arr[1] >>= 5;
    int16_t arr16[2] = {-200, -400};
    arr16[0] >>= 3;
    arr16[1] >>= 4;
    int8_t arr8[2] = {-40, -80};
    arr8[0] >>= 2;
    arr8[1] >>= 3;

    struct Pair p = {-800, -400, -200, -40, (uint32_t)-400};
    p.s64 >>= 3;
    p.s32 >>= 3;
    p.s16 >>= 3;
    p.s8  >>= 2;
    p.u32 >>= 3;

    int64_t *ptr64 = &l64;
    *ptr64 >>= 1;

    printf("%lld %d %d %d %llu %u %u %u | %lld %d %d %d %llu | %d %d %d %d %d %d | %lld %d %d %d %u\n",
           (long long)l64, (int)l32, (int)l16, (int)l8,
           (unsigned long long)lu64, (unsigned)lu32, (unsigned)lu16, (unsigned)lu8,
           (long long)g_s64, (int)g_s32, (int)g_s16, (int)g_s8, (unsigned long long)g_u64,
           (int)arr[0], (int)arr[1], (int)arr16[0], (int)arr16[1], (int)arr8[0], (int)arr8[1],
           (long long)p.s64, (int)p.s32, (int)p.s16, (int)p.s8, (unsigned)p.u32);
    return 0;
}
