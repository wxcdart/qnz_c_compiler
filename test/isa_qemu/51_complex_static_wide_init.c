/* isa-skip: aarch32 riscv32
 * The local _Complex long long type requires the LP64 path. Check signed
 * and unsigned high bits, arithmetic, a cast, and an aggregate member. */
#include <stdio.h>

static _Complex long long gw = 9007199254740993LL - 9007199254740995iLL;
static _Complex unsigned long long gu = 0xfedcba9876543211ULL + 17i;
static const struct { _Complex long long z; } ga = {
    9007199254740997LL + (3 * 3i)
};

int main(void) {
    static _Complex long long sw = -9007199254740993LL + 9007199254740995iLL;
    static _Complex unsigned long long su = ((unsigned int)-1 + 2u) + 0xfedcba9876543213iULL;
    printf("%lld %lld %llx %llu\n", (long long)__real__ gw, (long long)__imag__ gw,
           (unsigned long long)__real__ gu, (unsigned long long)__imag__ gu);
    printf("%lld %lld %llu %llx\n", (long long)__real__ sw, (long long)__imag__ sw,
           (unsigned long long)__real__ su, (unsigned long long)__imag__ su);
    printf("%lld %lld\n", (long long)__real__ ga.z, (long long)__imag__ ga.z);
    return 0;
}
