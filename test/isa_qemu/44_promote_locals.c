/* Sprint 468: promote_locals turns non-address-taken scalar slots into one
 * temp each. Loops, conditionals, narrow types and shadowed scopes must
 * keep their values across the rewrite. */
#include <stdio.h>
__attribute__((noinline)) long loops(int n) {
    long acc = 0;
    int i = 0;
    while (i < n) {
        int step = i % 7;
        if (step > 3) acc += step * i; else acc -= step;
        i++;
    }
    for (int k = 0; k < 50; k++) {
        long t = acc + k;
        acc = t % 1000003;
    }
    return acc;
}
__attribute__((noinline)) long narrow(void) {
    char c = 100;
    short s = -30000;
    unsigned char u = 250;
    _Bool b = 0;
    for (int i = 0; i < 40; i++) {
        c += 3; s += 2000; u = (unsigned char)(u + 7); b = !b;
    }
    return c + s + u + b;
}
__attribute__((noinline)) int shadowed(int x) {
    int v = x + 1;
    { int v = x * 2; if (v > 10) v -= 3; x = v; }
    { long v = 5; v *= x; x = (int)(v % 977); }
    return v + x;
}
__attribute__((noinline)) int conds(int a, int b) {
    int r = 0;
    if (a > b) r = a - b; else if (a == b) r = 7; else r = b - a;
    switch (r % 4) { case 0: r += 11; break; case 1: r += 22; break; case 2: r += 33; break; default: r += 44; }
    return r;
}
int main(void) {
    printf("%ld %ld %d %d %d\n", loops(500), narrow(), shadowed(3), conds(9, 4), conds(2, 8));
    return 0;
}
