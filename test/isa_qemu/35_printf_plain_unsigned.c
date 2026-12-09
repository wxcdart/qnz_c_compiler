/* Sprint 457: the freestanding printf (zero_rt/core/stdio.c) started its
 * length at sizeof(long) == 8, so on LP64 a plain %u/%x/%o read a 64-bit
 * value: printf("%u", -3) printed 18446744073709551613 on aarch64 and
 * riscv64 instead of 4294967293. Only l, ll, j, z and t widen. This is
 * the "450 bit-field mismatch" (S7 line of test 30): the test itself was
 * right, the runtime printf was wrong. */
#include <stdio.h>
#include <stddef.h>

struct B { signed char a:3; unsigned char b:3; };

int main(void) {
    volatile int v = -3;
    volatile unsigned long long ull = 0xfffffffffffffffdULL;
    volatile long lv = -3;
    volatile size_t sz = (size_t)-3;
    struct B w; w.a = 5; w.b = 6;
    printf("%u %x %X %o %d\n", v, v, v, v, v);
    printf("%llu %llx %lu %lx %zu %zx\n", ull, ull, (unsigned long)lv, (unsigned long)lv, sz, sz);
    printf("%u %x %d %u\n", w.a, w.a, w.a, w.b);
    printf("%hhu %hu\n", (unsigned char)v, (unsigned short)v);
    return 0;
}
