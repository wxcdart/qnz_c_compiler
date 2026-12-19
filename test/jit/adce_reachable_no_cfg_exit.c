#include <stdlib.h>

/* The call returns no control at runtime, but its CFG still has a backedge
 * and no modeled exit. That must not make the error return unconditional. */
static __attribute__((noinline)) void finish(int rc) { exit(rc); }

static __attribute__((noinline)) int run(int nargs) {
    if (nargs < 2) return 2;
again:
    finish(0);
    goto again;
}

int main(void) {
    if (run(1) != 2) return 3;
    return run(2);
}
