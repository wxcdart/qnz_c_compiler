/* C23 _Decimal64 (x86-64): BID bit patterns carried in an FP temp
 * (raw bits, bit-preserving moves only); every operation lowers to
 * the libgcc-convention __bid_* helpers in zero_rt's soft_decimal.
 * This test prints the raw bit patterns of results, so a regression
 * to reading the pattern as a binary double fails the comparison.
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

typedef _Decimal64 d64;
static void show(const char *n, d64 v) {
    uint64_t w;
    memcpy(&w, &v, 8);
    printf("%s %016lx\n", n, (unsigned long)w);
}

static d64 add3(d64 a, d64 b, d64 c) { return a + b + c; }
static d64 idd(d64 a) { return a; }
static d64 vsum(int n, ...) {
    va_list ap;
    va_start(ap, n);
    d64 s = 0.0dd;
    for (int i = 0; i < n; i++) s += va_arg(ap, d64);
    va_end(ap);
    return s;
}
struct DS { int tag; d64 v; double d; };
static d64 g1;
static d64 garr[3];
static struct DS gs;
static d64 getv(struct DS *p) { return p->v; }


static const char expected[] =
    "lit 2fe462d53c8abac1\n"
    "litint 31c0000000000007\n"
    "litexp 346000000000025a\n"
    "lit01 31a0000000000001\n"
    "add 3180000000000177\n"
    "sub b18000000000004b\n"
    "mul 31800000000000f2\n"
    "div 2fcbd7a625405555\n"
    "neg b1a000000000000f\n"
    "add3 3160000000000f23\n"
    "id 31800000000003e7\n"
    "cmp 110001\n"
    "bool 0 1\n"
    "tern 31800000000000e1\n"
    "pluseq 3180000000000177\n"
    "minuseq 318000000000012c\n"
    "timeseq 3160000000002328\n"
    "diveq 31800000000001c2\n"
    "preinc 31a000000000003c\n"
    "postinc 31a000000000003c\n"
    "afterpost 31a0000000000046\n"
    "predec 31a000000000003c\n"
    "casts 3 -3 7\n"
    "fromint 31c000000000002a\n"
    "fromll b1c07048860ddf79\n"
    "toint 2\n"
    "tolong 9\n"
    "todbl 3fb999999999999a\n"
    "fromdbl 2fc38d7ea4c68000\n"
    "fromflt 31a0000000000019\n"
    "toflt 40490fd0\n"
    "cond ok\n"
    "cond2 ok\n"
    "glob 312000000004cb2f\n"
    "arr 31a0000000000023\n"
    "member 30a00000a205b064\n"
    "lmember 30c00000086deb2c\n"
    "viafunc 30c00000086deb2c\n"
    "local 31600000000022ab\n"
    "vsum 31a0000000000041\n"
    "loop 4\n"
    "switch ok\n";

int main(void) {
    d64 a = 1.5dd, b = 2.25dd;
    show("lit", 1.2345678901234567dd);
    show("litint", 7e0dd);
    show("litexp", 6.02e23dd);
    show("lit01", 0.1dd);
    show("add", a + b);
    show("sub", a - b);
    show("mul", 1.1dd * 2.2dd);
    show("div", 1.0dd / 3.0dd);
    show("neg", -a);
    show("add3", add3(a, b, 0.125dd));
    show("id", idd(9.99dd));
    printf("cmp %d%d%d%d%d%d\n", a < b, a <= b, a > b, a >= b, a == b, a != b);
    printf("bool %d %d\n", (int)!a, (int)!0.0dd);
    show("tern", a > b ? a : b);
    d64 x = a;
    x += b; show("pluseq", x);
    x -= 0.75dd; show("minuseq", x);
    x *= 3.0dd; show("timeseq", x);
    x /= 2.0dd; show("diveq", x);
    d64 y = 5.0dd;
    show("preinc", ++y);
    show("postinc", y++);
    show("afterpost", y);
    show("predec", --y);
    printf("casts %d %ld %lu\n", (int)3.99dd, (long)-3.99dd, (unsigned long)7.5dd);
    d64 from_i = 42;
    show("fromint", from_i);
    d64 from_ll = -123456789012345LL;
    show("fromll", from_ll);
    int iv = 2.5dd;
    printf("toint %d\n", iv);
    long lv = 0;
    lv = 9.99dd;
    printf("tolong %ld\n", lv);
    {
        double dv = (double)0.1dd;
        uint64_t db;
        memcpy(&db, &dv, 8);
        printf("todbl %016lx\n", (unsigned long)db);
        d64 back = (d64)0.1;
        show("fromdbl", back);
        float fv = 2.5f;
        show("fromflt", (d64)fv);
        float fo = (float)3.14159dd;
        uint32_t fb;
        memcpy(&fb, &fo, 4);
        printf("toflt %08x\n", (unsigned)fb);
    }
    if (0.00dd) printf("cond BAD\n"); else printf("cond ok\n");
    if (0.01dd) printf("cond2 ok\n");
    g1 = 3.14159dd;
    show("glob", g1);
    garr[0] = 1.0dd; garr[1] = 2.5dd; garr[2] = garr[0] + garr[1];
    show("arr", garr[2]);
    gs.tag = 9; gs.v = 2.718281828dd; gs.d = 0.25;
    show("member", gs.v);
    struct DS ls;
    ls.v = 1.41421356dd;
    show("lmember", ls.v);
    show("viafunc", getv(&ls));
    d64 loc = 8.875dd;
    show("local", loc);
    show("vsum", vsum(3, 1.0dd, 2.0dd, 3.5dd));
    int cnt = 0;
    for (d64 i = 0.0dd; i < 1.0dd; i += 0.25dd) cnt++;
    printf("loop %d\n", cnt);
    d64 sw = 2.0dd;
    switch ((int)sw) { case 2: printf("switch ok\n"); break; default: printf("switch BAD\n"); }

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

