/* Sprint 999: call-dense AArch32 main, frame >4095; pair high words were clobbered by large-offset spill-store scratch. */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
static long long f2i(double x) { if (!(x > -1e9 && x < 1e9)) return 0; return (long long)x; }
__attribute__((noinline)) double f(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) {
  double acc = 0;
  acc = acc * 3.0 + (double)p0;
  acc = acc * 3.0 + (double)p1;
  acc = acc * 3.0 + (double)p2;
  acc = acc * 3.0 + (double)p3;
  acc = acc * 3.0 + (double)p4;
  acc = acc * 3.0 + (double)p5;
  acc = acc * 3.0 + (double)p6;
  acc = acc * 3.0 + (double)p7;
  acc = acc * 3.0 + (double)p8;
  acc = acc * 3.0 + (double)p9;
  acc = acc * 3.0 + (double)p10;
  acc = acc * 3.0 + (double)p11;
  acc = acc * 3.0 + (double)p12;
  acc = acc * 3.0 + (double)p13;
  return acc;
}
__attribute__((noinline)) unsigned char g0(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) { return p0; }
__attribute__((noinline)) short g1(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) { return p1; }
__attribute__((noinline)) long long g2(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) { return p2; }
__attribute__((noinline)) float g3(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) { return p3; }
__attribute__((noinline)) float g4(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) { return p4; }
__attribute__((noinline)) signed char g5(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) { return p5; }
__attribute__((noinline)) short g6(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) { return p6; }
__attribute__((noinline)) unsigned int g7(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) { return p7; }
__attribute__((noinline)) float g8(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) { return p8; }
__attribute__((noinline)) float g9(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) { return p9; }
__attribute__((noinline)) float g10(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) { return p10; }
__attribute__((noinline)) unsigned char g11(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) { return p11; }
__attribute__((noinline)) int g12(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) { return p12; }
__attribute__((noinline)) long long g13(unsigned char p0, short p1, long long p2, float p3, float p4, signed char p5, short p6, unsigned int p7, float p8, float p9, float p10, unsigned char p11, int p12, long long p13) { return p13; }
int main(void) {
  volatile unsigned char a0 = (unsigned char)(-128LL);
  volatile short a1 = (short)(-2147483648LL);
  volatile long long a2 = (long long)(-4294967303LL);
  volatile float a3 = 1.0f;
  volatile float a4 = 1.0f;
  volatile signed char a5 = (signed char)4294967295LL;
  volatile short a6 = (short)(-128LL);
  volatile unsigned int a7 = (unsigned int)1000LL;
  volatile float a8 = 1e-3f;
  volatile float a9 = -3.25f;
  volatile float a10 = 0.5f;
  volatile unsigned char a11 = (unsigned char)3LL;
  volatile int a12 = (int)2147483648LL;
  volatile long long a13 = (long long)32768LL;
  double r = f(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13);
  { union { double x; unsigned long long u; } c; c.x = r; printf("%016llx\n", c.u); }
  { unsigned char v = g0(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13); printf("%llu\n", (unsigned long long)(v)); }
  { short v = g1(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13); printf("%lld\n", (long long)(v)); }
  { long long v = g2(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13); printf("%lld\n", (long long)(v)); }
  { float v = g3(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13); { union { float x; unsigned u; } c; c.x = v; printf("%08x\n", c.u); } }
  { float v = g4(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13); { union { float x; unsigned u; } c; c.x = v; printf("%08x\n", c.u); } }
  { signed char v = g5(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13); printf("%lld\n", (long long)(v)); }
  { short v = g6(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13); printf("%lld\n", (long long)(v)); }
  { unsigned int v = g7(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13); printf("%llu\n", (unsigned long long)(v)); }
  { float v = g8(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13); { union { float x; unsigned u; } c; c.x = v; printf("%08x\n", c.u); } }
  { float v = g9(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13); { union { float x; unsigned u; } c; c.x = v; printf("%08x\n", c.u); } }
  { float v = g10(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13); { union { float x; unsigned u; } c; c.x = v; printf("%08x\n", c.u); } }
  { unsigned char v = g11(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13); printf("%llu\n", (unsigned long long)(v)); }
  { int v = g12(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13); printf("%lld\n", (long long)(v)); }
  { long long v = g13(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13); printf("%lld\n", (long long)(v)); }
  return 0;
}
