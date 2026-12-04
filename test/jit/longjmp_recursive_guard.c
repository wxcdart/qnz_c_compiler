/* A function that only longjmps (no setjmp of its own) must keep the branch
 * guarding the longjmp at -O2. */
#include <setjmp.h>
#include <stdio.h>
static int f(jmp_buf e, int v, int d) {
    if (d > 0) return f(e, v, d - 1) + 1;
    longjmp(e, v);
    return -1;
}
int main(void) {
    jmp_buf e;
    int r = setjmp(e);
    if (r == 0) f(e, 42, 3);
    if (r != 42) { printf("FAIL %d\n", r); return 1; }
    printf("ok\n");
    return 0;
}
