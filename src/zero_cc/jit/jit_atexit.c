/* JIT atexit handler table: single shared instance (split from symbol_mgmt.h,
 * where each including translation unit had its own copy). */

#include "zero_cc/types/types.h"

static void (*g_jit_atexit_handlers[ZERO_CC_MAX_JIT_ATEXIT])(void);
static int g_jit_atexit_count = 0;

int zero_cc_jit_atexit(void (*fn)(void)) {
    if (!fn) return -1;
    if (g_jit_atexit_count < ZERO_CC_MAX_JIT_ATEXIT) {
        g_jit_atexit_handlers[g_jit_atexit_count++] = fn;
        return 0;
    }
    return -1;
}

void zero_cc_jit_atexit_run(void) {
    for (int i = g_jit_atexit_count - 1; i >= 0; i--) {
        if (g_jit_atexit_handlers[i]) {
            g_jit_atexit_handlers[i]();
        }
    }
    g_jit_atexit_count = 0;
}
