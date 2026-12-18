/* C23 decimal static initializers: file-scope scalars, brace
 * arrays and struct members, designated initializers, and static
 * locals fold through the typed decimal constant folder
 * (init_common.c zc_dec_const_bits over the dec_fold.h port of the
 * soft_decimal cores) and emit exact BID patterns. Expected output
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

typedef _Decimal64 d64;
static d64 g1 = 1.5dd;
static d64 g2 = 1.5dd + 2.25dd;
static d64 garr[3] = { 1.0dd, 2.5dd, 3.75dd };
struct DS { int tag; d64 v; };
static struct DS gs = { 9, 2.718281828dd };
static d64 sloc(void) { static d64 s = 6.25dd; return s; }
typedef _Decimal128 d128;
typedef _Decimal32 d32;
static d64 a1 = -1.5dd;
static d64 a2 = (d64)7 / 2;
static d64 a3 = (d64)0.1 + 0.2dd;
static d64 a4 = 2.5dd * 4.0dd - 1.0dd;
static d32 b1 = 1.5df;
static d32 b2 = 1.0df / 3.0df;
static d128 c1 = 1.5dl;
static d128 c2 = 1.0dl / 3.0dl;
static d128 c3 = (d128)0.1;
static d64 arr2[2] = { [1] = 9.5dd, [0] = 0.5dd };
struct S2 { d32 x; d128 y; int n; };
static struct S2 s2 = { 2.5df, 3.5dl, 7 };
static d64 negarr[2] = { -0.25dd, +4.5dd };
static d64 sloc2(void) { static d64 s = -2.75dd; return s; }
static d64 sloc3(void) { static d64 s = 1.5dd * 3.0dd; return s; }

/* Wrapper byte counts deliberately differ from each scalar bit width. */
typedef d32 row32[2];
typedef d64 row64[2];
typedef d128 row128[2];
static row32 grid32[3];
static row64 grid64[3];
static row128 grid128[3];
struct DecimalPointers {
    _Decimal32 *p32;
    _Decimal64 *p64;
    _Decimal128 *p128;
};
static struct DecimalPointers pointers = {&b1, &g2, &c1};

static int check_decimal_wrappers(void) {
    row32 (*p32)[3] = &grid32;
    row64 (*p64)[3] = &grid64;
    row128 (*p128)[3] = &grid128;
    (*p32)[1][1] = pointers.p32[0];
    (*p64)[1][1] = *pointers.p64;
    (*p128)[1][1] = *pointers.p128;
    return sizeof(*p32) == 24 && sizeof(*p64) == 48 && sizeof(*p128) == 96 &&
           memcmp(&grid32[1][1], &b1, sizeof(b1)) == 0 &&
           memcmp(&grid64[1][1], &g2, sizeof(g2)) == 0 &&
           memcmp(&grid128[1][1], &c1, sizeof(c1)) == 0;
}

static void run(void) {
    uint64_t w;
    memcpy(&w, &g1, 8); printf("g1 %016lx\n", (unsigned long)w);
    memcpy(&w, &g2, 8); printf("g2 %016lx\n", (unsigned long)w);
    memcpy(&w, &garr[2], 8); printf("arr %016lx\n", (unsigned long)w);
    memcpy(&w, &gs.v, 8); printf("mem %016lx\n", (unsigned long)w);
    d64 s = sloc(); memcpy(&w, &s, 8); printf("sloc %016lx\n", (unsigned long)w);

    uint64_t wB, w2B[2];
    memcpy(&wB, &a1, 8); printf("a1 %016lx\n", (unsigned long)wB);
    memcpy(&wB, &a2, 8); printf("a2 %016lx\n", (unsigned long)wB);
    memcpy(&wB, &a3, 8); printf("a3 %016lx\n", (unsigned long)wB);
    memcpy(&wB, &a4, 8); printf("a4 %016lx\n", (unsigned long)wB);
    uint32_t w3B; memcpy(&w3B, &b1, 4); printf("b1 %08x\n", (unsigned)w3B);
    memcpy(&w3B, &b2, 4); printf("b2 %08x\n", (unsigned)w3B);
    memcpy(w2B, &c1, 16); printf("c1 %016lx %016lx\n", (unsigned long)w2B[1], (unsigned long)w2B[0]);
    memcpy(w2B, &c2, 16); printf("c2 %016lx %016lx\n", (unsigned long)w2B[1], (unsigned long)w2B[0]);
    memcpy(w2B, &c3, 16); printf("c3 %016lx %016lx\n", (unsigned long)w2B[1], (unsigned long)w2B[0]);
    memcpy(&wB, &arr2[0], 8); printf("arr0 %016lx\n", (unsigned long)wB);
    memcpy(&wB, &arr2[1], 8); printf("arr1 %016lx\n", (unsigned long)wB);
    memcpy(&w3B, &s2.x, 4); printf("s2x %08x\n", (unsigned)w3B);
    memcpy(w2B, &s2.y, 16); printf("s2y %016lx %016lx\n", (unsigned long)w2B[1], (unsigned long)w2B[0]);
    memcpy(&wB, &negarr[0], 8); printf("neg0 %016lx\n", (unsigned long)wB);
    memcpy(&wB, &negarr[1], 8); printf("neg1 %016lx\n", (unsigned long)wB);
    d64 v = sloc2(); memcpy(&wB, &v, 8); printf("sloc2 %016lx\n", (unsigned long)wB);
    v = sloc3(); memcpy(&wB, &v, 8); printf("sloc3 %016lx\n", (unsigned long)wB);
}

static const char expected[] =
    "g1 31a000000000000f\n"
    "g2 3180000000000177\n"
    "arr 3180000000000177\n"
    "mem 30a00000a205b064\n"
    "sloc 3180000000000271\n"
    "a1 b1a000000000000f\n"
    "a2 31a0000000000023\n"
    "a3 2fcaa87bee538000\n"
    "a4 3180000000000384\n"
    "b1 3200000f\n"
    "b2 2f32dcd5\n"
    "c1 303e000000000000 000000000000000f\n"
    "c2 2ffca45894e48295 67d9da2155555555\n"
    "c3 2ffc314dc6448d93 3986922312364ce3\n"
    "arr0 31a0000000000005\n"
    "arr1 31a000000000005f\n"
    "s2x 32000019\n"
    "s2y 303e000000000000 0000000000000023\n"
    "neg0 b180000000000019\n"
    "neg1 31a000000000002d\n"
    "sloc2 b180000000000113\n"
    "sloc3 31800000000001c2\n";

int main(void) {
    if (!check_decimal_wrappers()) return 2;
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
