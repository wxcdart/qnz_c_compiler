/* Sprint 909: raw OP_MFENCE must execute, including on AArch64, where
 * its instruction word previously differed from the text DMB ISH. */
#include <stdio.h>

static volatile int payload;

int main(void) {
    payload = 909;
    __sync_synchronize();
    int seen = payload;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    printf("atomic fence: %d\n", seen);
    return seen != 909;
}
