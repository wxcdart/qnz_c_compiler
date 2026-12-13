/* Immediate fold must not fold a join use (Sprint 528).
 * The && result temp is MOV_IMM 0 on the short-circuit path and
 * MOV_IMM 1 on the fallthrough path; both definitions reach the
 * consuming AND. Reaching-use counting saw the single use from the
 * MOV_IMM 0 definition and folded `andq $0`, so ok always became 0
 * at -O1+ (and at -O0, where fusion/imm-fold also fired). The fold
 * now requires a single whole-function definition. */
#include <stdio.h>

volatile int v = 3;

int main(void)
{
    int ok = 1;
    int ai = 10; ai += v;   /* 13 */
    int ai2 = 10; ai2 *= v; /* 30 */
    int ai3 = 10; ai3 -= v; /* 7 */
    int ai4 = 10; ai4 /= v; /* 3 */
    ok &= ai == 13 && ai2 == 30 && ai3 == 7 && ai4 == 3;
    printf("ok=%d %d %d %d %d\n", ok, ai, ai2, ai3, ai4);
    return ok ? 0 : 1;
}
