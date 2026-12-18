/* Sprint 715: assigning a 64-bit integer member of a plain local struct
 * dropped the value on AArch32/RISC-V32. The struct was SROA'd into
 * per-member slots, but the ILP32 i64 assign path stored the (lo,hi)
 * pair through the contiguous-object address and SROA reads loaded one
 * word from the member slot. Such structs now stay contiguous on
 * 32-bit targets. Global/pointer/nested/array bases already worked. */
#include <stdio.h>

struct S { unsigned long long w; int i; };
struct T { long long v; int i; };
struct Inner { unsigned long long w; int i; };
struct Outer { int a; struct Inner in; };
struct Arr { unsigned long long w[2]; int i; };
struct D { double d; int i; };
struct Vol { volatile unsigned long long w; int i; };
struct E8 { int x; int y; };
struct HasE { struct E8 e; int i; };

static struct S g;
static volatile unsigned long long gv;
static int fails;

#define CK(id, cond) do { if (!(cond)) { printf("FAIL %d\n", id); fails++; } } while (0)

int main(void) {
    gv = 0x100000000ULL;
    struct S s; s.w = 0x100000000ULL; s.i = 7;
    CK(1, s.w == 0x100000000ULL); CK(2, s.i == 7);
    struct T t; t.v = -0x100000001LL;
    CK(3, t.v == -0x100000001LL);
    g.w = 0x200000000ULL; g.i = 3;
    CK(4, g.w == 0x200000000ULL); CK(5, g.i == 3);
    struct S s2; s2.w = 0; struct S *p2 = &s2; p2->w = 0x300000000ULL;
    CK(6, s2.w == 0x300000000ULL);
    struct Outer o; o.in.w = 0x400000000ULL;
    CK(7, o.in.w == 0x400000000ULL);
    struct Arr ar; ar.w[1] = 0x500000000ULL; ar.w[0] = 0x11;
    CK(8, ar.w[0] == 0x11); CK(9, ar.w[1] == 0x500000000ULL);
    struct S arr[2]; arr[1].w = 0x600000000ULL;
    CK(10, arr[1].w == 0x600000000ULL);
    struct D dd; dd.d = 1.5; dd.i = 9;
    CK(11, dd.d == 1.5); CK(12, dd.i == 9);
    struct Vol vv; vv.w = 0x900000000ULL;
    CK(13, vv.w == 0x900000000ULL);
    struct S c1; c1.w = gv; c1.w += 0x100; CK(14, c1.w == 0x100000100ULL);
    struct S c2; c2.w = gv; c2.w -= 1; CK(15, c2.w == 0xFFFFFFFFULL);
    struct S c3; c3.w = 3; c3.w <<= 33; CK(16, c3.w == 0x600000000ULL);
    struct S c4; c4.w = gv; c4.w |= 0x55; CK(17, c4.w == 0x100000055ULL);
    struct S c5; c5.w = 0x100000001ULL; c5.w *= 3; CK(18, c5.w == 0x300000003ULL);
    struct S c6; c6.w = gv; c6.w >>= 4; CK(19, c6.w == 0x10000000ULL);
    struct S e1; e1.w = (s.w = 0xA00000000ULL);
    CK(20, e1.w == 0xA00000000ULL); CK(21, s.w == 0xA00000000ULL);
    struct S u; u.w = 5; u.w++; CK(22, u.w == 6);
    struct S u2; u2.w = gv; ++u2.w; CK(23, u2.w == 0x100000001ULL);
    struct HasE he; struct E8 src = {111, 222};
    he.e = src; CK(24, he.e.x == 111 && he.e.y == 222);
    if (fails == 0) puts("ilp32 i64 member assign ok");
    return fails != 0;
}
