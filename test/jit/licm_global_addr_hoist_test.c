/* Sprint 1399: LICM hoists global-address materialization
 * (OP_MOV_GLOBAL/OP_LEA_RIP/OP_LEA) out of loops under a renamed
 * fresh dest. Lowering reuses scratch temps for global addresses, so
 * the original dest is defined before and used after the loop; the
 * rename must not disturb those uses, zero-trip loops, or a second
 * global addressed in the same loop nest. */
#include <stdio.h>
#include <string.h>

static unsigned char comp[100001];
static long other[1000];

int main(void) {
    /* Sieve shape: strided byte stores through a global base. */
    long total = 0;
    for (int r = 0; r < 3; r++) {
        memset(comp, 0, sizeof comp);
        int c = 0;
        for (long i = 2; i <= 100000; i++) {
            if (!comp[i]) {
                c++;
                for (long j = i * i; j <= 100000; j += i) comp[j] = 1;
            }
        }
        total += c;
    }
    if (total != 3L * 9592) { printf("sieve %ld\n", total); return 1; }

    /* Zero-trip: hoisted address must not change observable state. */
    comp[7] = 42;
    for (long j = 200000; j <= 100000; j++) comp[j] = 1;
    if (comp[7] != 42) { printf("zero-trip %d\n", comp[7]); return 2; }

    /* Two globals in one nest, plus a use after the loop. */
    for (int i = 0; i < 1000; i++) other[i] = i;
    long s = 0;
    for (int i = 0; i < 1000; i++) {
        comp[i] = (unsigned char)(other[i] & 1);
        s += other[i] + comp[i];
    }
    if (s != 499500 + 500) { printf("two-global %ld\n", s); return 3; }
    if (other[999] != 999 || comp[999] != 1) return 4;

    printf("PASS\n");
    return 0;
}
