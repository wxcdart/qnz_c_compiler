/* A narrower argument to a long long parameter is widened, whether the
 * callee is inlined or called (32-bit targets read a register pair). */
#include <stdio.h>

static long long id(long long v) { return v; }
static unsigned long long uid(unsigned long long v) { return v; }
static long long add(long long v) { return v + 1; }
static long long mix(int a, long long v, char b, long long w) { return a + v + b + w; }
long long ext(long long v);
long long ext(long long v) { return v; }

enum E { NEG = -5 };

int main(void) {
    volatile int i = -3;
    volatile unsigned u = 0x90000000u;
    volatile signed char sc = -2;
    volatile unsigned char uc = 200;
    volatile short sh = -300;
    volatile _Bool b = 1;
    volatile double d = -12345678901.5;
    volatile float f = -7.5f;
    enum E e = NEG;
    long long (*fp)(long long) = ext;
    int fail = 0;
#define CHECK(x) do { if (!(x)) { printf("line %d\n", __LINE__); fail = 1; } } while (0)
    CHECK(id(5) == 5 && id(-1) == -1 && id(0) == 0);
    CHECK(id(i) == -3 && add(i) == -2 && add(5) == 6);
    CHECK(id(u) == 2415919104LL && uid(u) == 2415919104ULL);
    CHECK(id(sc) == -2 && id(uc) == 200 && id(sh) == -300 && id(b) == 1);
    CHECK(id(e) == -5 && id('a') == 97);
    CHECK(uid(i) == 18446744073709551613ULL);
    CHECK(id(d) == -12345678901LL && id(f) == -7 && id(-2.5f) == -2);
    CHECK(ext(sc) == -2 && ext(u) == 2415919104LL && ext(e) == -5);
    CHECK(ext(d) == -12345678901LL && fp(f) == -7);
    CHECK(mix(i, i, sc, u) == 2415919096LL && mix(1, 2, 3, -4) == 2);
    if (!fail)
        puts("ok");
    return fail;
}
