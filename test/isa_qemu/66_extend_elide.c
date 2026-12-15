/* Sprint 563 (S-F): extension tracking.  Narrow loads already
 * zero-extend, so a following zero-extension is redundant while a
 * sign-extension of the same load is required; joins and loop
 * backedges must intersect guarantees, so a value that is narrow on
 * only one path keeps its extension.  Expected output is the gcc
 * oracle on every target. */
#include <stdio.h>

static unsigned char uc = 200;
static signed char sc = -5;
static unsigned short us = 60000;
static short ss = -1234;
static unsigned int ui = 4000000000u;
static int si = -123456;

__attribute__((noinline)) unsigned int f_uc(void) { return uc; }
__attribute__((noinline)) int f_sc(void) { return sc; }
__attribute__((noinline)) unsigned int f_us(void) { return us; }
__attribute__((noinline)) int f_ss(void) { return ss; }
__attribute__((noinline)) unsigned long long f_ui(void) { return ui; }
__attribute__((noinline)) long long f_si(void) { return si; }

/* Narrow on one arm only: the join must not elide the extension. */
__attribute__((noinline)) int join(int c) {
    int x;
    if (c) x = (unsigned char)200;
    else x = si;
    return x;
}

/* Loop-carried: the backedge value is a full int. */
__attribute__((noinline)) int loop_join(int n) {
    int x = (unsigned char)200;
    for (int i = 0; i < n; i++) x = si;
    return x;
}

/* Repeated widening of one narrow load. */
__attribute__((noinline)) int repeated(void) {
    unsigned char x = uc;
    unsigned int y = x;
    return (int)(y + 1);
}

/* Masked value is zero-extended; sign extension from 32 must stay
 * a no-op on the already non-negative result. */
__attribute__((noinline)) long long masked(unsigned int v) {
    return (int)(v & 0xffu);
}

int main(void) {
    printf("%u %d %u %d %llu %lld %d %d %d %d %d %lld %lld\n",
           f_uc(), f_sc(), f_us(), f_ss(), f_ui(), f_si(),
           join(1), join(0), loop_join(0), loop_join(2), repeated(),
           masked(0x1ffu), masked(0x80u));
    return 0;
}
