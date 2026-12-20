/* Fixed layout of the opt-in x86-64 SysV AOT callback pool. */
#ifndef ZERO_CC_X86_TRAMP_POOL_H
#define ZERO_CC_X86_TRAMP_POOL_H

#include <stdbool.h>
#include <stdlib.h>

#define ZC_X86_TRAMP_CAPACITY 8
#define ZC_X86_TRAMP_SLOT_BYTES 8
#define ZC_X86_TRAMP_ENTRY_BYTES 32

static inline bool zc_x86_tramp_pool_requested(void) {
    const char *value = getenv("ZC_X86_TRAMP_POOL");
    return value && value[0] == '1' && value[1] == '\0';
}

#endif
