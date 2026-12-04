#include <stdio.h>
/* Narrow signed loads must be sign-extended to the full register width:
 * AArch64 used the 32-bit SXTB/SXTH forms, zeroing bits 63:32, so widening to
 * long or comparing against a negative constant gave the wrong answer. */
int main(void) {
    signed char c[4] = {-3, 5, -128, 127};
    short h[4] = {-3, 300, -32768, 32767};
    int bad = 0;
    for (int i = 0; i < 4; i++) {
        long lc = c[i], lh = h[i];
        long long llc = c[i];
        if (lc != (long)c[i] || llc != lc) bad++;
        if (lc < -128 || lc > 127 || lh < -32768 || lh > 32767) bad++;
        printf("%ld %ld %d %d\n", lc, lh, c[i] == -3, h[i] == -3);
    }
    printf("%d\n", bad);
    return bad != 0;
}
