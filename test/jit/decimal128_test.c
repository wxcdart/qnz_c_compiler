/* C23 _Decimal128 (x86-64): BID bit patterns in an address-form
 * 16-byte object (SSE+SSEUP ABI, like __float128); every operation
 * lowers to the libgcc-convention __bid_*td helpers in zero_rt's
 * soft_decimal. This test prints the raw bit patterns of results,
 * so a regression to the double model fails the comparison.
 * Expected output was produced by host gcc-13; the test is
 * self-checking (PASS/FAIL + exit code). */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

static char out_buf[8192];
static int out_len;
#define printf(...) (out_len += snprintf(out_buf + out_len, sizeof(out_buf) - (size_t)out_len, __VA_ARGS__))

typedef _Decimal128 d128;
static void show(const char *n, d128 v) {
    uint64_t w[2];
    memcpy(w, &v, 16);
    printf("%s %016lx %016lx\n", n, (unsigned long)w[1], (unsigned long)w[0]);
}

static d128 add3(d128 a, d128 b, d128 c) { return a + b + c; }
static d128 idd(d128 a) { return a; }
static d128 vsum(int n, ...) {
    va_list ap;
    va_start(ap, n);
    d128 s = 0.0dl;
    for (int i = 0; i < n; i++) s += va_arg(ap, d128);
    va_end(ap);
    return s;
}
struct DS { int tag; d128 v; double d; };
static d128 g1;
static d128 garr[3];
static struct DS gs;
static d128 getv(struct DS *p) { return p->v; }

static void run(void) {
    d128 a = 1.5dl, b = 2.25dl;
    show("lit", 1.234567890123456789012345678901234dl);
    show("lit01", 0.1dl);
    show("add", a + b);
    show("sub", a - b);
    show("mul", 1.1dl * 2.2dl);
    show("div", 1.0dl / 3.0dl);
    show("neg", -a);
    show("add3", add3(a, b, 0.125dl));
    show("id", idd(9.99dl));
    printf("cmp %d%d%d%d%d%d\n", a < b, a <= b, a > b, a >= b, a == b, a != b);
    printf("bool %d %d\n", (int)!a, (int)!0.0dl);
    show("tern", a > b ? a : b);
    d128 x = a;
    x += b; show("pluseq", x);
    x -= 0.75dl; show("minuseq", x);
    x *= 3.0dl; show("timeseq", x);
    x /= 2.0dl; show("diveq", x);
    d128 y = 5.0dl;
    show("preinc", ++y);
    show("postinc", y++);
    show("afterpost", y);
    show("predec", --y);
    printf("casts %d %ld %lu\n", (int)3.99dl, (long)-3.99dl, (unsigned long)7.5dl);
    d128 from_i = 42;
    show("fromint", from_i);
    d128 from_ll = -123456789012345LL;
    show("fromll", from_ll);
    int iv = 2.5dl;
    printf("toint %d\n", iv);
    {
        double dv = (double)0.1dl;
        uint64_t db;
        memcpy(&db, &dv, 8);
        printf("todbl %016lx\n", (unsigned long)db);
        show("fromdbl", (d128)0.1);
        show("fromd64", (d128)2.5dd);
        _Decimal64 d64v = (_Decimal64)a;
        uint64_t w;
        memcpy(&w, &d64v, 8);
        printf("tod64 %016lx\n", (unsigned long)w);
    }
    if (0.00dl) printf("cond BAD\n"); else printf("cond ok\n");
    g1 = 3.14159dl;
    show("glob", g1);
    garr[0] = 1.0dl; garr[1] = 2.5dl; garr[2] = garr[0] + garr[1];
    show("arr", garr[2]);
    gs.tag = 9; gs.v = 2.718281828dl; gs.d = 0.25;
    show("member", gs.v);
    struct DS ls;
    ls.v = 1.41421356dl;
    show("lmember", ls.v);
    show("viafunc", getv(&ls));
    d128 loc = 8.875dl;
    show("local", loc);
    show("vsum", vsum(3, 1.0dl, 2.0dl, 3.5dl));
    /* Sprint 531: decimal array-member initializer (local + global,
     * all widths). Element flavor was dropped in the member builder
     * and _Decimal32/64 local leaves stored through the FP path. */
    {
        struct DA128 { d128 a[2]; int x; };
        struct DA128 la = {{1.5dl, 2.5dl}, 7};
        show("am128a", la.a[0]);
        show("am128b", la.a[1]);
        printf("am128x %d\n", la.x);
        struct DA64 { _Decimal64 a[2]; int x; };
        struct DA64 lb = {{1.5dd, 2.5dd}, 7};
        uint64_t w0, w1;
        memcpy(&w0, &lb.a[0], 8);
        memcpy(&w1, &lb.a[1], 8);
        printf("am64 %016lx %016lx %d\n", (unsigned long)w0,
               (unsigned long)w1, lb.x);
        struct DA32 { _Decimal32 a[2]; int x; };
        struct DA32 lc = {{1.5df, 2.5df}, 7};
        uint32_t u0, u1;
        memcpy(&u0, &lc.a[0], 4);
        memcpy(&u1, &lc.a[1], 4);
        printf("am32 %08x %08x %d\n", u0, u1, lc.x);
    }
    int cnt = 0;
    for (d128 i = 0.0dl; i < 1.0dl; i += 0.25dl) cnt++;
    printf("loop %d\n", cnt);
}

static const char expected[] =
    "lit 2ffe3cde6fff9732 de825cd07e96aff2\n"
    "lit01 303e000000000000 0000000000000001\n"
    "add 303c000000000000 0000000000000177\n"
    "sub b03c000000000000 000000000000004b\n"
    "mul 303c000000000000 00000000000000f2\n"
    "div 2ffca45894e48295 67d9da2155555555\n"
    "neg b03e000000000000 000000000000000f\n"
    "add3 303a000000000000 0000000000000f23\n"
    "id 303c000000000000 00000000000003e7\n"
    "cmp 110001\n"
    "bool 0 1\n"
    "tern 303c000000000000 00000000000000e1\n"
    "pluseq 303c000000000000 0000000000000177\n"
    "minuseq 303c000000000000 000000000000012c\n"
    "timeseq 303a000000000000 0000000000002328\n"
    "diveq 303c000000000000 00000000000001c2\n"
    "preinc 303e000000000000 000000000000003c\n"
    "postinc 303e000000000000 000000000000003c\n"
    "afterpost 303e000000000000 0000000000000046\n"
    "predec 303e000000000000 000000000000003c\n"
    "casts 3 -3 7\n"
    "fromint 3040000000000000 000000000000002a\n"
    "fromll b040000000000000 00007048860ddf79\n"
    "toint 2\n"
    "todbl 3fb999999999999a\n"
    "fromdbl 2ffc314dc6448d93 3986922312364ce3\n"
    "fromd64 303e000000000000 0000000000000019\n"
    "tod64 31a000000000000f\n"
    "cond ok\n"
    "glob 3036000000000000 000000000004cb2f\n"
    "arr 303e000000000000 0000000000000023\n"
    "member 302e000000000000 00000000a205b064\n"
    "lmember 3030000000000000 00000000086deb2c\n"
    "viafunc 3030000000000000 00000000086deb2c\n"
    "local 303a000000000000 00000000000022ab\n"
    "vsum 303e000000000000 0000000000000041\n"
    "am128a 303e000000000000 000000000000000f\n"
    "am128b 303e000000000000 0000000000000019\n"
    "am128x 7\n"
    "am64 31a000000000000f 31a0000000000019 7\n"
    "am32 3200000f 32000019 7\n"
    "loop 4\n";

int main(void) {
    run();
    int ok = (out_len == (int)strlen(expected)) && memcmp(out_buf, expected, out_len) == 0;
    if (!ok) {
        (void)!write(1, "MISMATCH\nexpected:\n", 19);
        (void)!write(1, expected, strlen(expected));
        (void)!write(1, "got:\n", 5);
        (void)!write(1, out_buf, (size_t)out_len);
    }
    printf(ok ? "PASS\n" : "FAIL\n");
    (void)!write(1, out_buf + strlen(expected), (size_t)(out_len - (int)strlen(expected)));
    return ok ? 0 : 1;
}

