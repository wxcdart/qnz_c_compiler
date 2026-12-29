/* `__attribute__((packed))` enums take the narrowest integer type, and an
 * enum too wide for 32 bits takes 64. */
#include <stdio.h>

typedef enum __attribute__((packed)) { U0, U1 = 200 } U8;
typedef enum __attribute__((packed)) E8 { SN = -5, SP = 100 } S8;
typedef enum { W = 40000 } __attribute__((packed)) U16;
typedef enum { HN = -300 } __attribute__((__packed__)) S16;
typedef enum { BIG = 0x100000000LL, BIG2 } L64;
static enum __attribute__((packed)) Q { QA = 7 } file_q = QA;

struct R { U8 a; S8 b; U16 c; S16 d; U8 e : 4; S8 f : 4; };

static struct R file_r = {U1, SN, W, HN, 3, -5};
static U8 bytes[3] = {U1, U0, 5};
static S8 signed_global = SN;
static L64 wide = BIG2;

__attribute__((noinline)) static long mix(U8 a, S8 b, U16 c, S16 d) {
    return a * 1000000L + b * 10000L + c + d;
}

static S8 narrow_signed(int x) { return x; }
static U8 narrow_unsigned(int x) { return x; }

int main(void) {
    int ok = 1;
#define CHECK(e) ((e) ? 1 : (printf("line %d failed\n", __LINE__), ok = 0))
    CHECK(sizeof(U8) == 1 && sizeof(S8) == 1 && sizeof(enum E8) == 1);
    CHECK(sizeof(U16) == 2 && sizeof(S16) == 2 && sizeof(L64) == 8);
    CHECK(sizeof(struct R) == 8 && sizeof bytes == 3 && sizeof file_q == 1);
    CHECK(file_q == 7 && signed_global == -5 && wide == 0x100000001LL);
    CHECK(file_r.a == 200 && file_r.b == -5 && file_r.c == 40000);
    CHECK(file_r.d == -300 && file_r.e == 3 && file_r.f == -5);
    CHECK(bytes[0] == 200 && bytes[2] == 5);
    volatile int k = 0x1fb;
    CHECK(narrow_signed(k) == -5 && narrow_unsigned(k) == 251);
    CHECK(mix(file_r.a, file_r.b, file_r.c, file_r.d) == 199989700);
    {
        enum __attribute__((packed)) Local { LA, LB = 130 } v = LB;
        enum { LC = -2 } __attribute__((packed)) w = LC;
        CHECK(sizeof v == 1 && sizeof(enum Local) == 1 && sizeof w == 1);
        CHECK(v == 130 && w == -2 && v > -1 && w < 0);
    }
    U8 a = U1;
    S8 b = SN;
    a += 100;
    b--;
    CHECK(a == 44 && b == -6);
    CHECK(_Generic(a, unsigned char: 1, default: 0));
    CHECK(_Generic(b, signed char: 1, default: 0));
    return !ok;
}
