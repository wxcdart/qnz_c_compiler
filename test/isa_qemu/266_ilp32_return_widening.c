/* Sprint 1574: on 32-bit targets a returned value was widened to long long by
 * the return type's signedness, so `return (unsigned)x;` sign extended. */
#include <stdio.h>
volatile unsigned m = 0xFFFFFFFEu; volatile int n = -5; volatile unsigned short us = 65535; volatile signed char sc = -1; volatile _Bool bt = 1;
static inline long long a1(unsigned a){ return a; }
static inline long long a2(unsigned a){ return a + 1; }
static inline unsigned long long a3(int a){ return a; }
static inline long long a4(unsigned short a){ return a; }
static inline long long a5(signed char a){ return a; }
static inline unsigned long long a6(signed char a){ return a; }
static inline long long a7(int a){ return a > 0 ? a : (unsigned)a; }
long long b3(int a){ return a; } unsigned long long b4(int a){ return a; } long long b5(unsigned short a){ return a; } unsigned long long b6(signed char a){ return a; }
long long b7(void){ return us; } long long b8(void){ return sc; } long long b9(void){ return -1; } long long c1(void){ return 0xFFFFFFFFu; } unsigned long long c2(void){ return sizeof(int) - 5; }
long long c3(int x){ return x == 1; } long long c4(void){ return bt; } long long c5(unsigned a){ return (int)a; } long long c6(int a){ return (unsigned)a; } long long c7(unsigned a){ return a >> 1; } long long c8(unsigned a, int b){ return a / b; } long long c9(unsigned char a){ return a - 2; }
struct B { unsigned f:32; unsigned g:5; int h:5; }; long long d1(struct B *p){ return p->f; } long long d2(struct B *p){ return p->g; } long long d3(struct B *p){ return p->h; }
int main(void){ struct B bb = { 0xFFFFFFFEu, 31, -1 };
 printf("%lld %lld %llu %lld %lld %llu %lld %lld\n", a1(m), a2(m), a3(n), a4(us), a5(sc), a6(sc), a7(n), a7(5));
 printf("%lld %llu %lld %llu %lld %lld %lld %lld %llu\n", b3(n), b4(n), b5(us), b6(sc), b7(), b8(), b9(), c1(), c2());
 printf("%lld %lld %lld %lld %lld %lld %lld %lld %lld %lld\n", c3(1), c4(), c5(m), c6(n), c7(m), c8(m, 1), c9(0), d1(&bb), d2(&bb), d3(&bb)); return 0; }
