#include <stdint.h>

_Alignas(16) static const unsigned char first[2] = {11, 23};
static _Alignas(32) const unsigned char middle[2] = {17, 29};
static const _Alignas(64) unsigned char last[2] = {19, 31};
_Alignas(16) volatile unsigned char external_order = 37;

__attribute__((noinline)) static int aligned(const volatile void *ptr, uintptr_t n) {
    return ((uintptr_t)ptr & (n - 1)) == 0;
}

int main(void) {
    return sizeof first != 2 || sizeof middle != 2 || sizeof last != 2 ||
           sizeof external_order != 1 || first[1] != 23 || middle[1] != 29 ||
           last[1] != 31 || external_order != 37 || !aligned(first, 16) ||
           !aligned(middle, 32) || !aligned(last, 64) || !aligned(&external_order, 16);
}
