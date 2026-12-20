/* Sprint 884: x86-64 SysV checked overflow involving __int128.
 * isa-skip: aarch32 aarch64 riscv32 riscv64
 */
#include <stdio.h>
#include <stdint.h>
typedef __int128 i128;
typedef unsigned __int128 u128;
static volatile u128 high = (u128)1 << 127;
static volatile u128 all = ~(u128)0;
static volatile u128 wide = ((u128)1 << 70) | 7;
static volatile int minus = -1;
static volatile unsigned long long umax = ~0ULL;
static int report(int flag, u128 out) {
    printf("%d %llx:%llx\n", flag, (unsigned long long)(out >> 64), (unsigned long long)out);
    return 0;
}
#define ROW(name, lhs, rhs, type) do { \
    type dst = (type)123; \
    int flag = __builtin_##name##_overflow((lhs), (rhs), &dst); \
    report(flag, (u128)dst); \
    printf("p=%d\n", __builtin_##name##_overflow_p((lhs), (rhs), (type)0)); \
} while (0)
int main(void) {
    ROW(add, (i128)wide, 5, i128);
    ROW(add, high, high, u128);
    ROW(add, (i128)high, minus, i128);
    ROW(add, all, (i128)-1, u128);
    ROW(add, all, (i128)-1, i128);
    ROW(add, all, (i128)high, i128);
    ROW(add, umax, umax, u128);
    ROW(add, wide, minus, int64_t);
    ROW(sub, (i128)high, 1, i128);
    ROW(sub, (u128)0, wide, u128);
    ROW(sub, (u128)0, high, i128);
    ROW(sub, (i128)-1, high, i128);
    ROW(sub, wide, wide, uint8_t);
    ROW(sub, (i128)-24, (i128)-11, int8_t);
    ROW(mul, (i128)high, minus, i128);
    ROW(mul, (i128)high, 1, i128);
    ROW(mul, all, 0, u128);
    ROW(mul, all, 2, u128);
    ROW(mul, (i128)-8, ((u128)1 << 124), i128);
    ROW(mul, (i128)-9, ((u128)1 << 124), i128);
    ROW(mul, (i128)-2, (u128)7, uint16_t);
    ROW(mul, (i128)-2, (u128)7, int16_t);
    int marker = 0;
    int flag = __builtin_add_overflow_p((u128)70, (i128)-3, (marker++, (u128)0));
    printf("marker=%d flag=%d\n", marker, flag);
    return 0;
}
