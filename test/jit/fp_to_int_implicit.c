/* Every implicit floating to integer conversion truncates the value, for
 * 64-bit and unsigned destinations too, on 32-bit targets as well. */
#include <stdio.h>

typedef long long ll;
typedef unsigned long long ull;
struct S { ll m; int k; unsigned u; short h; };

struct B { _Bool b:1; unsigned x:7; int y:5; long long z:40; unsigned u:32; };
static struct S g;
static ll gll = 10;
static unsigned gu;
static int gi = 10;
static int fail;

static ll rll(double x) { return x; }
static unsigned ru(double x) { return x; }
static unsigned au(unsigned x) { return x; }

#define CHECK(x) do { if (!(x)) { printf("line %d\n", __LINE__); fail = 1; } } while (0)

int main(void) {
    volatile double d = 3000000000.0, n = -12345678901.5, f = 7.9, h = -0.5;
    struct S s = {0}, *q = &s;

    s.m = n; s.k = f; s.u = d; s.h = f;
    CHECK(s.m == -12345678901LL && s.k == 7 && s.u == 3000000000u && s.h == 7);
    q->m = f; q->k = -f;
    CHECK(s.m == 7 && s.k == -7);
    g.m = n; g.u = d;
    CHECK(g.m == -12345678901LL && g.u == 3000000000u);

    struct B bf = {0}, *pb = &bf;
    bf.b = -h; bf.x = f; pb->y = -f; bf.z = n; bf.u = d;
    CHECK(bf.b == 1 && bf.x == 7 && bf.y == -7 && bf.z == -12345678901LL && bf.u == 3000000000u);

    ll a = n; unsigned b = d; ull w = -n;
    CHECK(a == -12345678901LL && b == 3000000000u && w == 12345678901ULL);
    a = f; b = f;
    CHECK(a == 7 && b == 7);
    gll = n; gu = d;
    CHECK(gll == -12345678901LL && gu == 3000000000u);
    static ll sl; sl = n;
    CHECK(sl == -12345678901LL);
    CHECK(rll(n) == -12345678901LL && ru(d) == 3000000000u && au(d) == 3000000000u);

    ll arr[2] = { n, 1 }; unsigned uarr[1] = { d };
    struct S init = { n, f, d, f };
    CHECK(arr[0] == -12345678901LL && uarr[0] == 3000000000u);
    CHECK(init.m == -12345678901LL && init.k == 7 && init.u == 3000000000u && init.h == 7);
    CHECK(((ll[]){ n })[0] == -12345678901LL && ((struct S){ n, f, d, f }).u == 3000000000u);

    ll c = 1; c += n;
    CHECK(c == -12345678900LL);
    unsigned k = 1; k += d;
    CHECK(k == 3000000001u);
    gu = 1; gu += d;
    CHECK(gu == 3000000001u);
    gll = 1; gll += n;
    CHECK(gll == -12345678900LL);
    ll *pl = &c; c = 1; *pl += n;
    CHECK(c == -12345678900LL);
    unsigned ua[1] = {1}; ua[0] += d;
    CHECK(ua[0] == 3000000001u);
    struct S m = {1, 1, 1, 1}; m.m += n; m.u += d;
    CHECK(m.m == -12345678900LL && m.u == 3000000001u);

    /* a fraction survives the operation before the conversion */
    int li = 10, ia[1] = {10}, *pi = &ia[0];
    unsigned lu = 10;
    gi += h; li += h; ia[0] += h; lu += h;
    CHECK(gi == 9 && li == 9 && ia[0] == 9 && lu == 9);
    *pi += h;
    CHECK(ia[0] == 8);

    if (!fail)
        puts("ok");
    return fail;
}
