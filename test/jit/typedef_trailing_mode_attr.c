#include <stddef.h>
#include <stdio.h>

typedef unsigned int u8_t __attribute__((__mode__(__QI__)));
typedef signed int   s8_t __attribute__((__mode__(__QI__)));
typedef unsigned int u16_t __attribute__((__mode__(__HI__)));
typedef signed int   s16_t __attribute__((__mode__(__HI__)));
typedef unsigned int u32_t __attribute__((__mode__(__SI__)));
typedef signed int   s32_t __attribute__((__mode__(__SI__)));
typedef unsigned int u64_t __attribute__((__mode__(__DI__)));
typedef signed int   s64_t __attribute__((__mode__(__DI__)));

struct align_u8 { char c; u8_t x; };
struct align_u64 { char c; u64_t x; };

int main(void) {
    if (sizeof(u8_t) != 1 || sizeof(s8_t) != 1) return 1;
    if (sizeof(u16_t) != 2 || sizeof(s16_t) != 2) return 2;
    if (sizeof(u32_t) != 4 || sizeof(s32_t) != 4) return 3;
    if (sizeof(u64_t) != 8 || sizeof(s64_t) != 8) return 4;
    if (offsetof(struct align_u8, x) != 1) return 5;
    if (offsetof(struct align_u64, x) != 8) return 6;
    s8_t neg = -3;
    u8_t pos = 250;
    if ((int)neg != -3 || (unsigned)pos != 250) return 7;
    u64_t big = (1ULL << 40) + 7ULL;
    if (big != 1099511627783ULL) return 8;
    printf("typedef_trailing_mode_attr ok\n");
    return 0;
}
