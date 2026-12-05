/* Float-typed expressions must round to single precision at every site, not
 * just plain binary arithmetic: compound assignment used as a value, ++/--,
 * unary minus, int->float conversion, double->float casts, ternary/comma,
 * float returns and float arguments. Results are compared bit-for-bit with
 * the expected values computed from exactly representable steps. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
static int bad;
static void chk(const char *n, float got, float want) {
    uint32_t g, w; memcpy(&g, &got, 4); memcpy(&w, &want, 4);
    if (g != w) { printf("%s: got %08x want %08x\n", n, (unsigned)g, (unsigned)w); bad = 1; }
}
__attribute__((noinline)) float c1(float x, float a, float b) { float y = (x += a * b); return y; }
__attribute__((noinline)) float c2(float x, float a) { float y = (x *= a); return y + 0.0f; }
__attribute__((noinline)) float c3(float x, float a) { return (x -= a) + 0.0f; }
__attribute__((noinline)) float c4(float x, double d) { x += d; return x; }
__attribute__((noinline)) float c5(float x, double d) { float y = (x += d); return y; }
__attribute__((noinline)) float i1(float x) { float y = x++; return y + x; }
__attribute__((noinline)) float i2(float x) { float y = ++x; return y * 1.0f; }
__attribute__((noinline)) float i3(float x) { x++; return x; }
__attribute__((noinline)) float u1(float a, float b) { return -(a * b) + 0.0f; }
__attribute__((noinline)) float u2(float a, float b) { return -a * b + a; }
__attribute__((noinline)) float v1(int n) { return (float)n; }
__attribute__((noinline)) float v2(int n) { return (float)n + 0.0f; }
__attribute__((noinline)) float v3(long n) { return (float)n * 1.0f; }
__attribute__((noinline)) float v4(unsigned n) { float f = n; return f; }
__attribute__((noinline)) float v5(int n, float k) { return n + k; }
__attribute__((noinline)) float d1(double d) { return (float)d + 0.0f; }
__attribute__((noinline)) float d2(double d, float f) { return (float)d + f; }
__attribute__((noinline)) float t1(int s, float a, float b) { return (s ? a * b : a + b) + 0.0f; }
__attribute__((noinline)) float t2(float a, float b) { return (a, a * b) + 0.0f; }
__attribute__((noinline)) float t3(long n, int s) { return s ? n : 1.0f; }
__attribute__((noinline)) float t4(long n, int s) { return s ? 1.0f : n; }
__attribute__((noinline)) float r1(float a, float b) { return a * b; }
__attribute__((noinline)) float r2(float a, float b) { return r1(a, b) + r1(b, a) - r1(a, b); }
__attribute__((noinline)) float p1(float x) { return x; }
__attribute__((noinline)) float p2(float a, float b) { return p1(a * b) + 0.0f; }
__attribute__((noinline)) float p3(double d) { return p1(d); }
__attribute__((noinline)) float p4(int n) { return p1(n); }
__attribute__((noinline)) float a1(float *p, float a, float b) { *p = a * b; return *p + 0.0f; }
__attribute__((noinline)) float a2(float *p, double d) { return (*p = d) + 0.0f; }
__attribute__((noinline)) float a3(float *p, float a) { *p += a; return *p; }
__attribute__((noinline)) float a4(float *p, float a) { return (*p *= a) + 0.0f; }
__attribute__((noinline)) float a5(float *p) { return (*p)++ + 0.0f; }
int main(void) {
    volatile float a = 4097.0f, b = 4097.0f, c = -16785408.0f, big = 16777216.0f, one = 1.0f, m = 16777217.0f;
    volatile double dd = 16777217.0, dd2 = 0.1;
    volatile int n1 = 16777217, n2 = 33554435;
    volatile long l1 = 16777217L, l2 = 0x7fffff4000000001L;
    volatile unsigned u32 = 0xffffffffu;
    float buf = 16777216.0f;
    chk("c1", c1(c, a, b), 0.0f);
    chk("c2", c2(big, 1.0000001f), 16777218.0f);
    chk("c3", c3(big, 0.5f), 16777216.0f);
    chk("c4", c4(big, dd - big), 16777216.0f);
    chk("c5", c5(big, 1.0), 16777216.0f);
    chk("i1", i1(big), 33554432.0f);
    chk("i2", i2(big), 16777216.0f);
    chk("i3", i3(big), 16777216.0f);
    chk("u1", u1(a, b), -16785408.0f);
    chk("u2", u2(a, b), -16781312.0f);
    chk("v1", v1(n1), 16777216.0f);
    chk("v2", v2(n2), 33554436.0f);
    chk("v3", v3(l1), 16777216.0f);
    chk("v3b", v3(1099511627776L + 4398046511104L), 5497558138880.0f); /* 64-bit source, needs fcvt.d.l */
    chk("v4", v4(u32), 4294967296.0f);
    chk("v5", v5(n1, 0.0f), 16777216.0f);
    chk("d1", d1(dd), 16777216.0f);
    chk("d2", d2(dd, 0.0f), 16777216.0f);
    chk("t1", t1(1, a, b), 16785408.0f);
    chk("t2", t2(a, b), 16785408.0f);
    /* int-arm ternary: 2^62+2^38+2^9 must round straight to float
     * (0x1.000002p+62); via double it double-rounds to 2^62. */
    chk("t3", t3((1L << 62) + (1L << 38) + (1L << 9), 1), 0x1.000002p+62f);
    chk("t4", t4((1L << 62) + (1L << 38) + (1L << 9), 0), 0x1.000002p+62f);
    chk("r2", r2(a, b), 16785408.0f);
    chk("p2", p2(a, b), 16785408.0f);
    chk("p3", p3(dd), 16777216.0f);
    chk("p4", p4(n1), 16777216.0f);
    chk("a1", a1(&buf, a, b), 16785408.0f);
    chk("a2", a2(&buf, dd), 16777216.0f);
    buf = big; chk("a3", a3(&buf, 0.5f), 16777216.0f);
    buf = big; chk("a4", a4(&buf, 1.0000001f), 16777218.0f);
    buf = big; chk("a5", a5(&buf), 16777216.0f);
    (void)one; (void)m; (void)dd2; (void)l2;
    printf(bad ? "FAIL\n" : "ok\n");
    return bad;
}
