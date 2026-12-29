/* `field op= double` operates on the field's value, then truncates. */
#include <stdio.h>

struct B { unsigned pad:3; int y:5; unsigned x:7; long long z:40; unsigned long long q:40;
           unsigned u:32; int s:32; _Bool b:1; };
static struct B g = { 0, 10, 10, 10, 10, 10, 10, 0 };
static int fail;

#define CHECK(x) do { if (!(x)) { printf("line %d\n", __LINE__); fail = 1; } } while (0)

int main(void) {
    volatile double h = -0.5, k = 1.5, two = 2.5, big = 3000000000.0, wide = 100000000000.0;
    struct B s = { 5, 10, 10, 10, 10, 10, 10, 0 }, *p = &s;

    s.y += h; s.x += h; s.z += h; s.q += h; s.u += h; s.s += h;
    CHECK(s.y == 9 && s.x == 9 && s.z == 9 && s.q == 9 && s.u == 9 && s.s == 9);
    p->y *= k; p->x -= two; p->z /= two;
    CHECK(s.y == 13 && s.x == 6 && s.z == 3);
    s.y = -5; s.y *= two;
    CHECK(s.y == -12);
    s.z = -1000; s.z -= wide;
    CHECK(s.z == -100000001000LL);
    s.q = 1; s.q += wide;
    CHECK(s.q == 100000000001ULL);
    s.u = 1; s.u += big;
    CHECK(s.u == 3000000001u);
    s.u += h;
    CHECK(s.u == 3000000000u);
    g.y += h; g.u += big;
    CHECK(g.y == 9 && g.u == 3000000010u);
    CHECK((s.x += two) == 8);
    s.b += two;
    CHECK(s.b == 1 && s.pad == 5);
    if (!fail)
        puts("ok");
    return fail;
}
