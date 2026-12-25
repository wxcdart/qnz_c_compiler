#include "probe.h"

int main(void) {
    struct words value = { 29, -31 };
    if (!observe(13, 19, -1234567890123LL, 6.25, value, 37)) return 1;
    if (!formatted("%d|%d|%lld|%.1f|%d", 13, 9, 1234567890123LL, 2.5, 77)) return 2;
    if (!after_stack(1, 2, 3, 4, 5, 6, 7, 8, 9, 19, -1234567890123LL, 6.25, value, 37)) return 4;
#ifdef __riscv
    _Complex double named;
    __real__ named = 41.5;
    __imag__ named = -7.5;
    if (!after_complex(1, 2, 3, 4, 5, 6, 7, named, 19, -1234567890123LL, 6.25, value, 37)) return 3;
#endif
    return 0;
}
