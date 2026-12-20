/* Sprint 868: neither half format may round through a binary64 midpoint. */
#if defined(__x86_64__) && !defined(_WIN32)
#include <stdint.h>
#include <string.h>

static volatile long double h = 1.0L + 0x1p-11L + 0x1p-60L;
static volatile long double hsub = 0x1p-25L + 0x1p-84L;
static volatile _Float16 h_widen = 0x1p-20F16;
static volatile _Float16 h_static = (_Float16)(1.0L + 0x1p-11L + 0x1p-60L);
static uint16_t hf(_Float16 x) { uint16_t bits; memcpy(&bits, &x, 2); return bits; }

#if defined(__BFLT16_MANT_DIG__) || defined(__ZEROCC__)
static volatile long double b = -(1.0L + 0x1p-8L + 0x1p-60L);
static volatile long double bsub = 0x1p-134L + 0x1p-193L;
static volatile __bf16 b_widen = 0x1p-130BF16;
static volatile __bf16 b_static = (__bf16)(1.0L + 0x1p-8L + 0x1p-60L);
static uint16_t bf(__bf16 x) { uint16_t bits; memcpy(&bits, &x, 2); return bits; }
#endif

int main(void) {
    if (hf(h_static) != 0x3c01 || hf((_Float16)h) != 0x3c01 || hf((_Float16)hsub) != 1) return 1;
    if ((long double)h_widen != 0x1p-20L || h_widen + 1.0L != 1.0L + 0x1p-20L) return 2;
#if defined(__BFLT16_MANT_DIG__) || defined(__ZEROCC__)
    if (bf(b_static) != 0x3f81 || bf((__bf16)b) != 0xbf81 || bf((__bf16)bsub) != 1) return 3;
    if ((long double)b_widen != 0x1p-130L || b_widen + 1.0L != 1.0L) return 4;
#endif
    return 0;
}
#else
int main(void) { return 0; }
#endif
