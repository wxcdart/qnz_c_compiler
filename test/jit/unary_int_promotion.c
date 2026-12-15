/* Sprint 569: unary + - ~ apply the integer promotions (C11 6.5.3.3).
 * The semantic visitor stamped the operand type on the unary node, so
 * ~(unsigned char) carried a uint,1 temp tag against the promoted-int
 * NOT width mark (type-tag I1 in the Sprint 567 NEON vbsl* inlines,
 * which compute (~mask) on 8/16-bit lanes), and sizeof(~c) was 1. */
#include <stdio.h>

static unsigned char bsel8(unsigned char m, unsigned char a, unsigned char b) {
    return (unsigned char)((m & a) | ((~m) & b));
}
static unsigned short bsel16(unsigned short m, unsigned short a, unsigned short b) {
    return (unsigned short)((m & a) | ((~m) & b));
}

int main(void) {
    unsigned char uc = 1;
    unsigned short us = 2;
    signed char sc = 3;
    short ss = 4;
    int bad = 0;
    if (sizeof(~uc) != sizeof(int)) bad = 1;
    if (sizeof(~us) != sizeof(int)) bad = 2;
    if (sizeof(-sc) != sizeof(int)) bad = 3;
    if (sizeof(+ss) != sizeof(int)) bad = 4;
    if (sizeof(++uc) != sizeof(unsigned char)) bad = 5;
    if (~uc != -2) bad = 6;
    if (~us != -3) bad = 7;
    if (-uc != -1) bad = 8;
    if (bsel8(0xF0, 0xAB, 0xCD) != 0xAD) bad = 9;
    if (bsel16(0xFF00, 0xABCD, 0x1234) != 0xAB34) bad = 10;
    printf(bad ? "FAIL %d\n" : "all ok\n", bad);
    return bad;
}
