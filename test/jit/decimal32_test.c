/* C23 _Decimal32 (x86-64): BID bit patterns in an integer temp
 * (the pattern in the low 32 bits of an FP register at call
 * boundaries); every operation lowers to the libgcc-convention
 * __bid_*sd helpers in zero_rt's soft_decimal. This test prints
 * the raw bit patterns of results, so a regression to reading the
 * pattern as a binary float fails the comparison. Expected output
 * was produced by host gcc-13; the test is self-checking
 * (PASS/FAIL + exit code). */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <unistd.h>

static char out_buf[8192];
static int out_len;
#define printf(...) (out_len += snprintf(out_buf + out_len, sizeof(out_buf) - (size_t)out_len, __VA_ARGS__))

typedef _Decimal32 d32;
static void show(const char *n, d32 v) {
    uint32_t w;
    memcpy(&w, &v, 4);
    printf("%s %08x\n", n, (unsigned)w);
}

static d32 add3(d32 a, d32 b, d32 c) { return a + b + c; }
static d32 idd(d32 a) { return a; }
static d32 vsum(int n, ...) {
    va_list ap;
    va_start(ap, n);
    d32 s = 0.0df;
    for (int i = 0; i < n; i++) s += va_arg(ap, d32);
    va_end(ap);
    return s;
}
struct DS { int tag; d32 v; double d; };
static d32 g1;
static d32 garr[3];
static struct DS gs;
static d32 getv(struct DS *p) { return p->v; }

static void run(void) {
    d32 a = 1.5df, b = 2.25df;
    show("lit", 1.234567df);
    show("lit01", 0.1df);
    show("add", a + b);
    show("sub", a - b);
    show("mul", 1.1df * 2.2df);
    show("div", 1.0df / 3.0df);
    show("neg", -a);
    show("add3", add3(a, b, 0.125df));
    show("id", idd(9.99df));
    printf("cmp %d%d%d%d%d%d\n", a < b, a <= b, a > b, a >= b, a == b, a != b);
    printf("bool %d %d\n", (int)!a, (int)!0.0df);
    show("tern", a > b ? a : b);
    d32 x = a;
    x += b; show("pluseq", x);
    x -= 0.75df; show("minuseq", x);
    x *= 3.0df; show("timeseq", x);
    x /= 2.0df; show("diveq", x);
    d32 y = 5.0df;
    show("preinc", ++y);
    show("postinc", y++);
    show("afterpost", y);
    show("predec", --y);
    printf("casts %d %ld %lu\n", (int)3.99df, (long)-3.99df, (unsigned long)7.5df);
    d32 from_i = 42;
    show("fromint", from_i);
    int iv = 2.5df;
    printf("toint %d\n", iv);
    {
        double dv = (double)0.1df;
        uint64_t db;
        memcpy(&db, &dv, 8);
        printf("todbl %016lx\n", (unsigned long)db);
        show("fromdbl", (d32)0.1);
        show("fromd64", (d32)2.5dd);
        _Decimal64 d64v = (_Decimal64)a;
        uint64_t w;
        memcpy(&w, &d64v, 8);
        printf("tod64 %016lx\n", (unsigned long)w);
        float fv = (float)3.14159df;
        uint32_t fb;
        memcpy(&fb, &fv, 4);
        printf("toflt %08x\n", (unsigned)fb);
        show("fromflt", (d32)2.5f);
    }
    if (0.00df) printf("cond BAD\n"); else printf("cond ok\n");
    g1 = 3.14159df;
    show("glob", g1);
    garr[0] = 1.0df; garr[1] = 2.5df; garr[2] = garr[0] + garr[1];
    show("arr", garr[2]);
    gs.tag = 9; gs.v = 2.71828df; gs.d = 0.25;
    show("member", gs.v);
    struct DS ls;
    ls.v = 1.41421df;
    show("lmember", ls.v);
    show("viafunc", getv(&ls));
    d32 loc = 8.875df;
    show("local", loc);
    show("vsum", vsum(3, 1.0df, 2.0df, 3.5df));
    int cnt = 0;
    for (d32 i = 0.0df; i < 1.0df; i += 0.25df) cnt++;
    printf("loop %d\n", cnt);
}

static const char expected[] =
    "lit 2f92d687\n"
    "lit01 32000001\n"
    "add 31800177\n"
    "sub b180004b\n"
    "mul 318000f2\n"
    "div 2f32dcd5\n"
    "neg b200000f\n"
    "add3 31000f23\n"
    "id 318003e7\n"
    "cmp 110001\n"
    "bool 0 1\n"
    "tern 318000e1\n"
    "pluseq 31800177\n"
    "minuseq 3180012c\n"
    "timeseq 31002328\n"
    "diveq 318001c2\n"
    "preinc 3200003c\n"
    "postinc 3200003c\n"
    "afterpost 32000046\n"
    "predec 3200003c\n"
    "casts 3 -3 7\n"
    "fromint 3280002a\n"
    "toint 2\n"
    "todbl 3fb999999999999a\n"
    "fromdbl 2f0f4240\n"
    "fromd64 32000019\n"
    "tod64 31a000000000000f\n"
    "toflt 40490fd0\n"
    "fromflt 32000019\n"
    "cond ok\n"
    "glob 3004cb2f\n"
    "arr 32000023\n"
    "member 300425d4\n"
    "lmember 3002286d\n"
    "viafunc 3002286d\n"
    "local 310022ab\n"
    "vsum 32000041\n"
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
