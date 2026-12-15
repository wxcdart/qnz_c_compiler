/* Sprint 561 (S-E): allocator coalescing hints + loop-weighted spill
 * costs. Shapes that must stay correct while the allocator shares
 * registers between copy/two-address partners:
 *  - loop-carried pointer used as a two-address source every iteration
 *    (the destination must NOT take the pointer's register: the value
 *    flows around the backedge past its last textual use);
 *  - promoted-local update `t = x + 1; x = t` in a loop (reverse hint);
 *  - call arguments dying at the call and a return-value copy;
 *  - register pressure with many live locals plus a hot scratch temp
 *    (spill choice must keep the loop-hot temp in a register).
 * Self-checking; prints ok=1 on success. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

__attribute__((noinline)) unsigned long scan(const char *s, int n, int sep) {
    /* The hash intentionally wraps at the machine-word width. */
    unsigned long w = 0, h = 5381;
    int in = 0;
    for (int i = 0; i < n; i++) {
        char c = s[i];
        h = h * 33 + c;
        if (c == sep) in = 0;
        else if (!in) { in = 1; w++; }
    }
    return w * 1000003 + h;
}

__attribute__((noinline)) long bump(long x, long n) {
    for (long i = 0; i < n; i++) {
        long t = x + 1;
        x = t;
        long u = x * 3;
        x = u - 2;
    }
    return x;
}

__attribute__((noinline)) long sum6(long a, long b, long c, long d, long e, long f) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f;
}

__attribute__((noinline)) long pressure(long n) {
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8;
    long acc = 0;
    for (long i = 0; i < n; i++) {
        acc += (i * 33 + a) ^ (b + c);
        a += acc & 1;
        b += a & 2;
        c += b & 4;
        d += c & 8;
        e += d & 16;
        f += e & 32;
        g += f & 64;
        h += g & 128;
    }
    return acc + a + b + c + d + e + f + g + h;
}

int main(void) {
    int ok = 1;
    int N = 1 << 16;
    char *s = malloc(N);
    if (!s) return 1;
    for (int i = 0; i < N; i++) s[i] = (i % 11 == 0) ? ' ' : 'a' + i % 26;
    unsigned long t = 0;
    for (int r = 0; r < 8; r++) t += scan(s, N, ' ' + (r & 1));
    free(s);
    /* Expected values computed with host gcc -O2. */
    if (t != 5603765237648822724UL) { printf("scan=%lu\n", t); ok = 0; }
    if (bump(1, 10) != 88573) { printf("bump=%ld\n", bump(1, 10)); ok = 0; }
    if (sum6(1, 2, 3, 4, 5, 6) != 91) { printf("sum6=%ld\n", sum6(1, 2, 3, 4, 5, 6)); ok = 0; }
    long p = pressure(1000);
    if (p != 16638959L) { printf("pressure=%ld\n", p); ok = 0; }
    printf("pressure=%ld ok=%d\n", p, ok);
    return ok ? 0 : 1;
}
