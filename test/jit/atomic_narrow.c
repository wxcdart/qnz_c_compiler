/* Sprint 1392: atomic operand registers, narrow widths and result extension. */
#include <stdio.h>
static int fail;
#define CHECK(x) do { if (!(x)) { printf("line %d\n", __LINE__); fail = 1; } } while (0)
unsigned g; unsigned char gc; signed char gsc; short gs;
__attribute__((noinline)) unsigned many(unsigned a, unsigned b, unsigned c, unsigned d, unsigned e, unsigned f) {
    unsigned h = a*7, i = b*11, j = c*13, k = d*17, l = e*19, m = f*23;
    unsigned o1 = __atomic_exchange_n(&g, h, 5);
    unsigned o2 = __atomic_fetch_add(&g, i, 5);
    unsigned o3 = __atomic_fetch_or(&g, j, 5);
    unsigned o4 = __atomic_fetch_and(&g, k, 5);
    unsigned o5 = __atomic_fetch_xor(&g, l, 5);
    unsigned o6 = __atomic_exchange_n(&g, m, 5);
    CHECK(o2 == h); CHECK(o3 == h + i); CHECK(o4 == ((h+i)|j)); CHECK(o5 == (((h+i)|j)&k));
    CHECK(o6 == ((((h+i)|j)&k)^l)); CHECK(g == m);
    return o1 + a + b + c + d + e + f + h + i + j + k + l + m;
}
struct N { unsigned char a, b, c, d; } n = { 1, 2, 3, 4 };
_Atomic short agh = -3; unsigned char garr[4] = { 7, 8, 9, 10 };
__attribute__((noinline)) void neighbors(void) {
    for (int i = 0; i < 4; i++) {
        unsigned char *p = &garr[i], old = *p;
        CHECK(__atomic_fetch_add(p, 250, 5) == old);
        CHECK(__atomic_exchange_n(p, old, 5) == (unsigned char)(old + 250));
    }
    CHECK(garr[0] == 7 && garr[1] == 8 && garr[2] == 9 && garr[3] == 10);
    __atomic_fetch_or(&n.b, 0xf0, 5); __atomic_fetch_and(&n.c, 1, 5); __atomic_fetch_xor(&n.d, 0xff, 5);
    CHECK(n.a == 1 && n.b == 0xf2 && n.c == 1 && n.d == 0xfb);
    CHECK(__atomic_add_fetch(&agh, -1, 5) == -4);
    agh += 1; CHECK(agh == -3); CHECK(agh++ == -3); CHECK(--agh == -3); CHECK(++agh == -2);
    _Atomic unsigned char uc = 255; CHECK(uc++ == 255); CHECK(uc == 0); CHECK(--uc == 255);
    uc &= 15; CHECK(uc == 15);
    unsigned w = 4000000000u; unsigned wo = __sync_val_compare_and_swap(&w, 4000000000u, 3000000000u); CHECK(wo == 4000000000u);
    unsigned we = 3000000000u; CHECK(__atomic_compare_exchange_n(&w, &we, 5u, 0, 5, 5) && w == 5);
}
int main(void) {
    neighbors();
    _Atomic unsigned x; x = 3000000000u; CHECK((unsigned)x == 3000000000u);
    CHECK((x += 5) == 3000000005u); CHECK(x++ == 3000000005u); CHECK(--x == 3000000005u);
    g = 4; CHECK(many(1,2,3,4,5,6) == 4 + 21 + 7+22+39+68+95+138); 
    unsigned e = g; CHECK(__atomic_compare_exchange_n(&g, &e, 9u, 0, 5, 5)); CHECK(g == 9);
    e = 1; CHECK(!__atomic_compare_exchange_n(&g, &e, 10u, 0, 5, 5)); CHECK(e == 9 && g == 9);
    CHECK(__sync_bool_compare_and_swap(&g, 9u, 11u)); CHECK(__sync_val_compare_and_swap(&g, 11u, 12u) == 11u && g == 12);
    gc = 200; unsigned char ec = 200;
    CHECK(__atomic_compare_exchange_n(&gc, &ec, 201, 0, 5, 5) && gc == 201);
    CHECK(__atomic_exchange_n(&gc, 250, 5) == 201); CHECK(__atomic_fetch_add(&gc, 10, 5) == 250 && gc == 4);
    CHECK(__sync_bool_compare_and_swap(&gc, 4, 250) && gc == 250);
    CHECK(__sync_val_compare_and_swap(&gc, 250, 130) == 250 && gc == 130);
    gsc = -5; signed char es = -5;
    CHECK(__atomic_compare_exchange_n(&gsc, &es, -7, 0, 5, 5) && gsc == -7);
    CHECK(__atomic_exchange_n(&gsc, -9, 5) == -7); CHECK(__atomic_fetch_add(&gsc, -1, 5) == -9);
    CHECK(__sync_bool_compare_and_swap(&gsc, -10, -3) && gsc == -3);
    CHECK(__sync_val_compare_and_swap(&gsc, -3, -4) == -3 && gsc == -4);
    gs = -500; short eh = -500;
    CHECK(__atomic_compare_exchange_n(&gs, &eh, -700, 0, 5, 5) && gs == -700);
    CHECK(__atomic_fetch_add(&gs, -1, 5) == -700);
    CHECK(__sync_bool_compare_and_swap(&gs, -701, 3) && gs == 3);
    _Atomic signed char ac = -3; ac += 1; CHECK(ac == -2); CHECK(ac++ == -2); CHECK(ac == -1);
    _Atomic _Bool ab = 0; ab = 1; CHECK(ab == 1);
    if (!fail) puts("ok");
    return fail;
}
