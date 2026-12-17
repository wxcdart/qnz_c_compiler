/* Sprint 657: general fixed-width 32-bit integer div/mod by constant
 * auto-vectorization via magic-number division (OP_V128_MULHI +
 * OP_V128_SHR_IMM), signed via absolute value, mod via quotient.
 * Expected values are the scalar model on every target at -O0..-O3,
 * including INT_MIN/INT_MAX/UINT_MAX dividends, negative and
 * power-of-two divisors, a divisor above INT32_MAX, runtime bounds
 * with scalar tails, a conditional diamond, and a mixed-width load.
 * Checksums are unsigned (wrap-defined). */
#include <stdio.h>
#include <limits.h>

static int ia[256], io[256];
static unsigned ua[256], uo[256];
static short sa[256];

__attribute__((noinline)) static void sdiv7(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] / 7;
}
__attribute__((noinline)) static void smod_neg10(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] % -10;
}
__attribute__((noinline)) static void sdiv_neg8_fixed(void) {
    for (int i = 0; i < 64; i++) io[i] = ia[i] / -8;
}
__attribute__((noinline)) static void smod_intmin(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] % INT_MIN;
}
__attribute__((noinline)) static void sdiv_neg1(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] / -1;
}
__attribute__((noinline)) static void udiv10(int n) {
    for (int i = 0; i < n; i++) uo[i] = ua[i] / 10u;
}
__attribute__((noinline)) static void umod10(int n) {
    for (int i = 0; i < n; i++) uo[i] = ua[i] % 10u;
}
__attribute__((noinline)) static void udiv_big(int n) {
    for (int i = 0; i < n; i++) uo[i] = ua[i] / 4000000000u;
}
__attribute__((noinline)) static void umod_big_fixed(void) {
    for (int i = 0; i < 64; i++) uo[i] = ua[i] % 3000000007u;
}
__attribute__((noinline)) static void two_divisors(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] / 7 + ia[i] % 1000003;
}
__attribute__((noinline)) static void diamond_div(int n) {
    for (int i = 0; i < n; i++) io[i] = ia[i] > 0 ? ia[i] / 7 : ia[i] / -7;
}
__attribute__((noinline)) static void mixed_div(int n) {
    for (int i = 0; i < n; i++) io[i] = (ia[i] + sa[i]) / 13;
}

static unsigned cks_i(int n) {
    unsigned s = 0;
    for (int i = 0; i < n; i++) s += (unsigned)io[i] * 2654435761u + (unsigned)i;
    return s;
}
static unsigned cks_u(int n) {
    unsigned s = 0;
    for (int i = 0; i < n; i++) s += uo[i] * 2654435761u + (unsigned)i;
    return s;
}

int main(void) {
    for (int i = 0; i < 256; i++) {
        ia[i] = i * 1234567 - 100000000;
        ua[i] = (unsigned)i * 2654435761u + 12345u;
        sa[i] = (short)(i * 37 - 4000);
    }
    ia[0] = INT_MIN + 1; ia[1] = INT_MAX; ia[2] = -1; ia[3] = 0;
    ia[4] = INT_MIN; ia[5] = 7; ia[6] = -7; ia[7] = 1000003;
    ua[0] = UINT_MAX; ua[1] = 0x80000000u; ua[2] = 0; ua[3] = 9u;
    ua[4] = 4000000000u; ua[5] = 3999999999u;

    sdiv7(251);        printf("%u %d %d\n", cks_i(251), io[0], io[1]);
    smod_neg10(251);   printf("%u %d %d\n", cks_i(251), io[0], io[1]);
    sdiv_neg8_fixed(); printf("%u %d\n", cks_i(64), io[4]);
    smod_intmin(251);  printf("%u %d %d\n", cks_i(251), io[1], io[4]);
    ia[4] = INT_MIN + 5; /* avoid INT_MIN / -1 UB in the next shape */
    sdiv_neg1(251);    printf("%u %d %d\n", cks_i(251), io[1], io[2]);
    ia[4] = INT_MIN;
    udiv10(251);       printf("%u %u\n", cks_u(251), uo[0]);
    umod10(251);       printf("%u %u\n", cks_u(251), uo[0]);
    udiv_big(251);     printf("%u %u %u\n", cks_u(251), uo[0], uo[4]);
    umod_big_fixed();  printf("%u %u\n", cks_u(64), uo[0]);
    two_divisors(251); printf("%u %d\n", cks_i(251), io[1]);
    diamond_div(251);  printf("%u %d %d\n", cks_i(251), io[1], io[2]);
    mixed_div(251);    printf("%u %d\n", cks_i(251), io[1]);
    sdiv7(3);          printf("%u\n", cks_i(3));
    umod10(0);         printf("%u\n", cks_u(0));
    return 0;
}
