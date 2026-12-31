/* Sprint 1530: ADCE deleted the instructions that write AVX-512 opmask
 * registers, so -O2 read a stale k register after _kand_mask16 and friends. */
#include <stdio.h>
#include <immintrin.h>

#ifndef __ZEROCC__
__attribute__((target("avx512f,avx512dq,avx512bw")))
#endif
static int run(unsigned x, unsigned y) {
    __mmask16 a = _cvtu32_mask16(x);
    __mmask16 b = _cvtu32_mask16(y);
    if (_cvtmask16_u32(_kand_mask16(a, b)) != 0x000F) return 1;
    if (_cvtmask16_u32(_kor_mask16(a, b)) != 0x0FFF) return 2;
    if (_cvtmask16_u32(_kxor_mask16(a, b)) != 0x0FF0) return 3;
    if (_cvtmask16_u32(_knot_mask16(a)) != 0xFF00) return 4;
    return 0;
}

int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f") || !__builtin_cpu_supports("avx512bw")) {
        printf("AVX-512 not supported by host CPU (skipped)\n");
        return 0;
    }
#endif
    volatile unsigned x = 0x00FF, y = 0x0F0F;
    int rc = run(x, y);
    if (rc) printf("FAIL: opmask op %d\n", rc);
    else printf("opmask writes ok\n");
    return rc;
}
