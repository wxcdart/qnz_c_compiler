/* RV64 widens 32-bit scalars by sign extension, uint32_t included (Sprint
 * 1604). Calls go through mismatched function pointers so the other side
 * sees the whole register. Other targets leave those bits unspecified.
 * isa-ref-std: gnu17 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

typedef unsigned long long u64;
static uint32_t lit(void) { return 0x80000000u; }
static uint32_t pass(uint32_t a) { return a; }
static inline uint32_t flip(uint32_t a) { return a ^ 1u; }
static uint32_t inl(uint32_t a) { return flip(a); }
static uint32_t dbl(double d) { return d; }
static u64 sum(uint32_t a) { u64 x = a; return x + (a >> 4) + (a > 5u) + a / 7u; }

#if defined(__riscv) && __riscv_xlen == 64
static u64 reg(u64 x) { return x; }
static u64 stk(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, u64 h, u64 i, u64 j) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h;
    return i ^ (j * 3);
}
static u64 tail(int n, ...) {
    va_list ap;
    va_start(ap, n);
    u64 s = 0;
    while (n--) s = s * 31 + va_arg(ap, u64);
    va_end(ap);
    return s;
}
#endif

int main(void) {
    volatile uint32_t v = 0x80000001u;
    uint32_t x = pass(v), y = inl(v);
    printf("%llx %llx %llx %x\n", sum(x), sum(y), sum(dbl(3e9)), lit());
#if defined(__riscv) && __riscv_xlen == 64
    u64 (*volatile one)(uint32_t) = (u64 (*)(uint32_t))reg;
    u64 (*volatile ten)(int, int, int, int, int, int, int, int, uint32_t, uint32_t) =
        (u64 (*)(int, int, int, int, int, int, int, int, uint32_t, uint32_t))stk;
    u64 (*volatile old)() = (u64 (*)())reg;
    u64 (*volatile rl)(void) = (u64 (*)(void))lit;
    u64 (*volatile rp)(uint32_t) = (u64 (*)(uint32_t))pass;
    u64 (*volatile ri)(uint32_t) = (u64 (*)(uint32_t))inl;
    u64 (*volatile rd)(double) = (u64 (*)(double))dbl;
    printf("%llx %llx %llx %llx\n", one(v), one(0xdeadbeefu), one(v + v), old(v));
    printf("%llx %llx\n", ten(1, 2, 3, 4, 5, 6, 7, 8, v, 0xcafebabeu), tail(3, v, 0x80000000u, x));
    printf("%llx %llx %llx %llx\n", rl(), rp(v), ri(v), rd(3e9));
#endif
    return 0;
}
