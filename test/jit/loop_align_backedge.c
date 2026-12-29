/* Sprint 1411: x86-64 loop-header alignment pads backedge labels at
 * -O2+. Exercise the label shapes the pad must not disturb: nested
 * loops, continue/break, a backward goto, a switch inside a loop,
 * and a computed-goto label inside a loop body. */
#include <stdio.h>

static unsigned char comp[1001];

int main(void) {
    long total = 0;
    for (int r = 0; r < 3; r++) {
        for (int i = 0; i <= 1000; i++) comp[i] = 0;
        int c = 0;
        for (long i = 2; i <= 1000; i++) {
            if (comp[i]) continue;
            c++;
            for (long j = i * i; j <= 1000; j += i) comp[j] = 1;
        }
        total += c;
    }

    long acc = 0;
    long k = 0;
again:
    k++;
    switch (k % 4) {
    case 0: acc += 1; break;
    case 1: acc += 10; break;
    case 2: acc += 100; break;
    default: acc += 1000; break;
    }
    if (k < 40) goto again;

    static void *dispatch[] = {&&step_a, &&step_b, &&step_c};
    long seen = 0;
    for (int i = 0; i < 30; i++) {
        goto *dispatch[i % 3];
    step_a:
        seen += 1;
        continue;
    step_b:
        seen += 2;
        continue;
    step_c:
        seen += 3;
        continue;
    }

    printf("%ld %ld %ld\n", total, acc, seen);
    return (total == 504 && acc == 11110 && seen == 60) ? 0 : 1;
}
