/* Sprint 491: fused compare+branch correctness. Exercises every signed and
 * unsigned condition code in if/else, loop, and early-return positions,
 * keeps a multi-use boolean live past its branch (fusion must skip it),
 * and checks FP compare/branch (never fused) alongside. */
#include <stdio.h>

__attribute__((noinline)) int sels(int a, int b) {
    int r = 0;
    if (a < b) r += 1; else r += 2;
    if (a <= b) r += 4; else r += 8;
    if (a > b) r += 16; else r += 32;
    if (a >= b) r += 64; else r += 128;
    if (a == b) r += 256; else r += 512;
    if (a != b) r += 1024; else r += 2048;
    return r;
}

__attribute__((noinline)) int selu(unsigned a, unsigned b) {
    int r = 0;
    if (a < b) r += 1; else r += 2;
    if (a <= b) r += 4; else r += 8;
    if (a > b) r += 16; else r += 32;
    if (a >= b) r += 64; else r += 128;
    return r;
}

__attribute__((noinline)) int sumlt(int n) {
    int s = 0;
    for (int i = 0; i < n; ++i) {
        if (i >= 3) break;
        s += i * 10;
    }
    return s;
}

__attribute__((noinline)) int early(long x, long y) {
    if (x != y) return (int)(x - y);
    return 777;
}

__attribute__((noinline)) int multiuse(int a, int b) {
    int t = a < b;          /* boolean value used after the branch */
    if (t) a += 100;
    return a + t;
}

__attribute__((noinline)) int fpsel(double a, double b) {
    int r = 0;
    if (a < b) r += 3;
    if (a >= b) r += 40;
    if (a != b) r += 500;
    return r;
}

__attribute__((noinline)) int chain(int x) {
    if (x < 0) return 1;
    else if (x < 10) return 2;
    else if (x < 100) return 3;
    else return 4;
}

int main(void) {
    int r = 0;
    r += sels(3, 7); r += sels(7, 3); r += sels(5, 5); r += sels(-4, 2);
    r += selu(3u, 7u); r += selu(7u, 3u); r += selu(0u, 4294967295u);
    r += sumlt(10); r += sumlt(1);
    r += early(9, 4); r += early(6, 6);
    r += multiuse(1, 2); r += multiuse(2, 1);
    r += fpsel(1.5, 2.5); r += fpsel(2.5, 1.5); r += fpsel(2.5, 2.5);
    r += chain(-5) + chain(5) + chain(50) + chain(500);
    printf("%d\n", r);
    return r & 255;
}
