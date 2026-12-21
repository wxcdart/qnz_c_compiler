/* Sprint 924: a large frame must save the caller's s0 before setting
 * the new frame pointer. Check stdout and process exit in both paths. */
#include <stdio.h>
#ifndef FRAME_SIZE
#define FRAME_SIZE 2200
#endif
static __attribute__((noinline)) int worker(void) {
    volatile unsigned char bytes[FRAME_SIZE];
    bytes[0] = 111;
    bytes[sizeof bytes - 1] = 41;
    return bytes[sizeof bytes - 1] + 1;
}
int main(void) {
    if (worker() != 42) return 1;
    puts("big frame: value ok");
    return 0;
}
