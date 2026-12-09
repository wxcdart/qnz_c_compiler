/* Sprint 450: a bit-field whose declared type is wider than the fields
 * before it packs at the next free bit (GCC layout), it does not start
 * a new aligned allocation unit.  `struct { unsigned a:3; int b:5;
 * unsigned long long c:40; unsigned d:1; }` is 8 bytes with c at bit 8
 * on every target ABI; zerocc laid it out as 16 bytes with c in its
 * own 8-byte unit, and the 64-bit-unit read-modify-write truncated to
 * 32 bits on aarch32/riscv32 (d read back 0, c lost its top byte).
 * Shapes below cover packing after smaller fields, the straddle rule
 * (a field that would cross its declared type's boundary moves to the
 * next boundary), signed wide fields, non-bit-field neighbours, packed
 * structs, and static initialization.  Layout is identical on all
 * five ISAs for these shapes, so stdout diffs cleanly against the
 * musl-gcc reference. */
#include <stdio.h>
#include <string.h>

struct S1 { unsigned a:3; int b:5; unsigned long long c:40; unsigned d:1; };
struct S2 { unsigned a:30; unsigned long long c:40; };
struct S3 { unsigned long long c:40; unsigned a:3; };
struct S5 { unsigned short a:3; unsigned b:5; unsigned long long c:40; };
struct S7 { signed char a:3; long long c:40; }; /* signed char: plain-char signedness differs per ABI */
struct S8 { unsigned a:3; unsigned long long c:40; unsigned long long d:40; };
struct S9 { unsigned a:3; unsigned long long c:40; char e; };
struct S10 { char x; unsigned a:3; unsigned long long c:40; };
struct S12 { unsigned long long c:40; };
struct S13 { unsigned a:3; unsigned long long c:40; unsigned d:30; };
struct S15 { unsigned a:3; unsigned :5; unsigned long long c:40; };
struct S17 { unsigned a:1; unsigned long long c:63; };
struct __attribute__((packed)) S21 {
    unsigned a:3; int b:5; unsigned long long c:40; unsigned d:1;
};
struct __attribute__((packed)) P1 { unsigned a:30; unsigned long long c:40; };
struct Z3 { unsigned a:3; unsigned long long :0; unsigned b:5; };
struct Z4 { unsigned long long :0; unsigned b:5; };
struct A10 { char x; unsigned a:3 __attribute__((aligned(8))); unsigned b:5; };
struct A11 { unsigned long long c:40 __attribute__((aligned(16))); };
enum E { E0, E1 };
struct E1s { unsigned a:3; enum E e:2; unsigned long long c:40; };
struct B1 { _Bool a:1; unsigned long long c:40; };

static struct S1 g1 = {5, -3, 0xABCDEF1234ULL, 1};

#define SHOW(T, var, assign) do { \
    T var; memset(&var, 0, sizeof var); assign; \
    printf("%s sizeof=%zu align=%zu bytes:", #T, sizeof(T), _Alignof(T)); \
    unsigned char *p_ = (unsigned char *)&var; \
    for (size_t i_ = 0; i_ < sizeof var; i_++) printf(" %02x", p_[i_]); \
    printf("\n"); } while (0)

int main(void) {
    SHOW(struct S1, s1, s1.a=5; s1.b=-3; s1.c=0xABCDEF1234ULL; s1.d=1);
    SHOW(struct S2, s2, s2.a=0x2AAAAAAA; s2.c=0xABCDEF1234ULL);
    SHOW(struct S3, s3, s3.c=0xABCDEF1234ULL; s3.a=5);
    SHOW(struct S5, s5, s5.a=5; s5.b=17; s5.c=0xABCDEF1234ULL);
    SHOW(struct S7, s7, s7.a=5; s7.c=-0x123456789LL);
    SHOW(struct S8, s8, s8.a=5; s8.c=0xABCDEF1234ULL; s8.d=0x123456789AULL);
    SHOW(struct S9, s9, s9.a=5; s9.c=0xABCDEF1234ULL; s9.e=0x7f);
    SHOW(struct S10, s10, s10.x=0x11; s10.a=5; s10.c=0xABCDEF1234ULL);
    SHOW(struct S12, s12, s12.c=0xABCDEF1234ULL);
    SHOW(struct S13, s13, s13.a=5; s13.c=0xABCDEF1234ULL; s13.d=0x2AAAAAAA);
    SHOW(struct S15, s15, s15.a=5; s15.c=0xABCDEF1234ULL);
    SHOW(struct S17, s17, s17.a=1; s17.c=0x7ABCDEF123456789ULL);
    SHOW(struct S21, s21, s21.a=5; s21.b=-3; s21.c=0xABCDEF1234ULL; s21.d=1);
    SHOW(struct E1s, e1, e1.a=5; e1.e=E1; e1.c=0xABCDEF1234ULL);
    SHOW(struct B1, b1, b1.a=1; b1.c=0xABCDEF1234ULL);
    SHOW(struct P1, p1, p1.a=0x2AAAAAAA; p1.c=0xABCDEF1234ULL);
    SHOW(struct Z3, z3, z3.a=5; z3.b=17);
    SHOW(struct Z4, z4, z4.b=17);
    SHOW(struct A10, a10, a10.x=0x11; a10.a=5; a10.b=17);
    SHOW(struct A11, a11, a11.c=0xABCDEF1234ULL);

    struct S1 v; memset(&v, 0, sizeof v);
    v.a = 5; v.b = -3; v.c = 0xABCDEF1234ULL; v.d = 1;
    printf("S1 a=%u b=%d c=%llx d=%u\n", v.a, v.b, v.c, v.d);
    v.c = 0xFFFFFFFFFFULL; v.a = 0; v.b = 0; v.d = 0;
    printf("S1 a=%u b=%d c=%llx d=%u\n", v.a, v.b, v.c, v.d);
    v.c += 1; v.d |= 1; v.a ^= 7;
    printf("S1 a=%u b=%d c=%llx d=%u\n", v.a, v.b, v.c, v.d);
    printf("g1 a=%u b=%d c=%llx d=%u sizeof=%zu\n",
           g1.a, g1.b, g1.c, g1.d, sizeof g1);
    struct S7 w; memset(&w, 0, sizeof w);
    w.a = 5; w.c = -0x123456789LL;
    printf("S7 a=%u c=%lld\n", w.a, w.c);
    w.c >>= 4;
    printf("S7 c=%lld\n", w.c);
    struct P1 q; memset(&q, 0, sizeof q);
    q.a = 0x2AAAAAAA; q.c = 0xABCDEF1234ULL;
    printf("P1 a=%x c=%llx\n", q.a, q.c);
    q.c += 1; q.c >>= 4;
    printf("P1 c=%llx\n", q.c);
    struct S3 t; memset(&t, 0, sizeof t);
    t.c = 0xABCDEF1234ULL; t.a = 5;
    printf("S3 c=%llx a=%u\n", t.c, t.a);
    return 0;
}
