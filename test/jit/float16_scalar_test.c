/* _Float16 scalar type (x86-64): storage, conversions, arithmetic, calls.
 * Output is compared against gcc -mavx512fp16. */
#include <stdio.h>
#include <string.h>

static char out_buf[4096];
static int out_len;
#define printf(...) (out_len += snprintf(out_buf + out_len, sizeof(out_buf) - (size_t)out_len, __VA_ARGS__))

static unsigned short bits(_Float16 h) { unsigned short u; memcpy(&u, &h, 2); return u; }
static _Float16 fromb(unsigned short u) { _Float16 h; memcpy(&h, &u, 2); return h; }

_Float16 g1 = 1.5f;
_Float16 garr[4] = {1, 2.5f, -3, 0.1f};
struct S { int a; _Float16 h; _Float16 k[2]; } gs = {1, 6.0e-8f, {7, -0.5}};

static _Float16 add(_Float16 a, _Float16 b) { return a + b; }
static _Float16 scale(_Float16 a, int n) { return a * n; }
static int cmp(_Float16 a, _Float16 b) { return a < b ? -1 : (a > b ? 1 : 0); }
static double widen(_Float16 a) { return a; }

/* Expected output, produced by gcc -mavx512fp16 (hardware _Float16). */
static const char expected[] =
    "sizeof 2 12\n"
    "g 3e00 3c00 4100 c200 2e66\n"
    "gs 0001 4700 b800\n"
    "a,b 3e00 4080\n"
    "ops 42c0 434d 3a00\n"
    "+= 4100\n"
    "post++ 4300\n"
    "pre++ 4480\n"
    "-- 4100\n"
    "postval 4100 4300\n"
    "preval 4480 4480\n"
    "cmp 1 0 1 1\n"
    "neg c480 8000\n"
    "int 2 -2\n"
    "cast 4200 2e66 7c00\n"
    "sub 0011 7bff\n"
    "call 46c0 46c0 1 2.25\n"
    "lit 4200 3a00\n"
    "va 4.5 2.25\n"
    "arr 4800 4200 c200\n"
    "struct 3954 3c00 3f00\n"
    "static 7bff\n"
    "conv 4.5 2.25 4080 4080\n"
    "loop 14\n"
    "tern 4480\n"
    "fromint 4700 5100\n"
    "round 1.00390625 2.00390625\n"
    "suffix 4300\n"
    "toint 65504 100\n";

int main(void) {
    printf("sizeof %d %d\n", (int)sizeof(_Float16), (int)sizeof(struct S));
    printf("g %04x %04x %04x %04x %04x\n", bits(g1), bits(garr[0]), bits(garr[1]), bits(garr[2]), bits(garr[3]));
    printf("gs %04x %04x %04x\n", bits(gs.h), bits(gs.k[0]), bits(gs.k[1]));
    _Float16 a = 1.5f, b = 2.25f;
    printf("a,b %04x %04x\n", bits(a), bits(b));
    _Float16 c = a * b;
    _Float16 d = a + b - 0.1f;
    _Float16 e = b / 3;
    printf("ops %04x %04x %04x\n", bits(c), bits(d), bits(e));
    a += 1; printf("+= %04x\n", bits(a));
    a++; printf("post++ %04x\n", bits(a));
    ++a; printf("pre++ %04x\n", bits(a));
    a--; --a; printf("-- %04x\n", bits(a));
    _Float16 pv = a++; printf("postval %04x %04x\n", bits(pv), bits(a));
    _Float16 nv = ++a; printf("preval %04x %04x\n", bits(nv), bits(a));
    printf("cmp %d %d %d %d\n", a > b, a == b, a != b, b <= a);
    printf("neg %04x %04x\n", bits(-a), bits(-fromb(0)));
    printf("int %d %d\n", (int)b, (int)-b);
    _Float16 f = (_Float16)3; _Float16 h = (_Float16)0.1; _Float16 i = (_Float16)100000.0;
    printf("cast %04x %04x %04x\n", bits(f), bits(h), bits(i));
    _Float16 sub = (_Float16)1.0e-6f;
    printf("sub %04x %04x\n", bits(sub), bits((_Float16)65519.0f));
    printf("call %04x %04x %d %g\n", bits(add(a, b)), bits(scale(b, 3)), cmp(a, b), widen(b));
    printf("lit %04x %04x\n", bits(add(1, 2)), bits(add(0.5f, 0.25f)));
    printf("va %g %g\n", (double)a, (double)b);
    _Float16 arr[3] = {1, 2.5f, -3};
    _Float16 *p = arr; p[1] += 0.5f; *p = 8;
    printf("arr %04x %04x %04x\n", bits(arr[0]), bits(arr[1]), bits(arr[2]));
    struct S s = {2, 0.333f, {1, 2}};
    s.h *= 2; s.k[1] -= 0.25f;
    printf("struct %04x %04x %04x\n", bits(s.h), bits(s.k[0]), bits(s.k[1]));
    static _Float16 st = 65504;
    printf("static %04x\n", bits(st));
    float fl = a; double db = b; _Float16 fromf = fl * 0.5f; _Float16 fromd = db;
    printf("conv %g %g %04x %04x\n", (double)fl, db, bits(fromf), bits(fromd));
    double tot = 0; for (_Float16 x = 0; x < 4; x += 0.5f) tot += x;
    printf("loop %g\n", tot);
    _Float16 t = a > b ? a : b;
    printf("tern %04x\n", bits(t));
    int n = 7; _Float16 fi = n; unsigned long ul = 40; _Float16 fu = ul;
    printf("fromint %04x %04x\n", bits(fi), bits(fu));
    {
        _Float16 u = fromb(0x3c01), v = fromb(0x3c03);
        _Float16 hp = u * v, hs = u + v;
        double prod = hp, sum = hs;
        printf("round %.12g %.12g\n", prod, sum);
        _Float16 w = 1.5f16 + 2.0f16;
        printf("suffix %04x\n", bits(w));
        long big = (long)(fromb(0x7bff)); unsigned char uc = (unsigned char)fromb(0x5640);
        printf("toint %ld %d\n", big, uc);
    }
#undef printf
    if (strcmp(out_buf, expected) != 0) {
        fputs("MISMATCH\n--- got ---\n", stdout); fputs(out_buf, stdout);
        fputs("--- expected ---\n", stdout); fputs(expected, stdout);
        return 1;
    }
    puts("float16_scalar: OK");
    return 0;
}
