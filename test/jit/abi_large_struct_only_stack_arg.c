/* Sprint 1533: a by-value struct over 256 bytes that was the only stack
 * argument was copied to a scratch buffer and never pushed by the machine
 * code emitter, so the callee read garbage. */
#include <stdio.h>

typedef struct { long w[33]; } S264;
typedef struct { long w[200]; } S1600;

__attribute__((noinline)) static long sum264(S264 s) {
    long t = 0;
    for (int i = 0; i < 33; i++) t += s.w[i] * (i + 1);
    return t;
}
__attribute__((noinline)) static long sum1600(S1600 s) {
    long t = 0;
    for (int i = 0; i < 200; i++) t += s.w[i] * (i + 1);
    return t;
}
__attribute__((noinline)) static long with_int(int k, S264 s) { return sum264(s) + k; }

static S264 g264;
static S1600 g1600;

int main(void) {
    long want264 = 0, want1600 = 0;
    for (int i = 0; i < 200; i++) {
        g1600.w[i] = i + 3;
        want1600 += (long)(i + 3) * (i + 1);
        if (i < 33) {
            g264.w[i] = i + 7;
            want264 += (long)(i + 7) * (i + 1);
        }
    }
    S264 local = g264;
    S264 *p = &local;
    int bad = 0;
    if (sum264(g264) != want264) bad |= 1;
    if (sum264(local) != want264) bad |= 2;
    if (sum264(*p) != want264) bad |= 4;
    if (sum1600(g1600) != want1600) bad |= 8;
    if (with_int(5, local) != want264 + 5) bad |= 16;
    if (bad) printf("FAIL: %d\n", bad);
    else printf("ok\n");
    return bad;
}
