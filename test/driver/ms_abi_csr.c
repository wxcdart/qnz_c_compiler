/* ms_abi callees must preserve rbx, rsi, rdi, rbp and r12-r15.  Spilled
 * parameters, locals and temporaries may not reach into that save area. */
#include <stdint.h>

__attribute__((noinline, ms_abi))
uint64_t csr_params(uint64_t v0, uint64_t v1, uint64_t v2, uint64_t v3,
                    uint64_t v4, uint64_t v5) {
    uint64_t r0 = v0 << (v3 & 7), r1 = v1 << (v4 & 7), r2 = v2 >> (v5 & 7);
    uint64_t r3 = v3 << (v3 & 3), r4 = v4 >> (v3 & 3);
    int64_t r5 = (-(int64_t)(v5 + 100)) >> (v3 & 3);
    v3 <<= (v0 & 3);
    v4 >>= (v1 & 3);
    return r0 + r1 + r2 + r3 + r4 + (uint64_t)r5 + v3 + v4;
}

static __attribute__((noinline, ms_abi)) void csr_bump(int *p) { *p += 1; }

__attribute__((noinline, ms_abi))
uint64_t csr_locals(uint64_t v0, uint64_t v1, uint64_t v2, uint64_t v3,
                    uint64_t v4, uint64_t v5) {
    int a = (int)v0, b = (int)v1, c = (int)v2;
    csr_bump(&a);
    csr_bump(&b);
    csr_bump(&c);
    return (uint64_t)(a + b * 10 + c * 100) + v3 + v4 + v5;
}

__attribute__((noinline, ms_abi))
uint64_t csr_pressure(uint64_t v0, uint64_t v1, uint64_t v2, uint64_t v3,
                      uint64_t v4, uint64_t v5) {
    int k = 0;
    uint64_t a = v0 * 3, b = v1 * 5, c = v2 * 7, d = v3 * 11, e = v4 * 13;
    uint64_t f = v5 * 17, g = v0 + v5, h = v1 + v4, i = v2 + v3;
    csr_bump(&k);
    return a + b + c + d + e + f + g + h + i + (uint64_t)k;
}
