/* Sprint 1572: optimizer rewrites dropped the C width mark that extends a
 * narrow result, so `0U ^ (short)x` sign extended at -O1 (c-torture pr48197)
 * and folded unsigned arithmetic did not wrap. */
#include <stdio.h>
#define NI __attribute__((noinline))
#define ID(N,T,U,EXPR) NI long long N(T a){ U z = 0, o = 1, m = -1; (void)z;(void)o;(void)m; return (long long)(EXPR); }
ID(a1,short,unsigned, z + a) ID(a2,short,unsigned, a + z) ID(a3,short,unsigned, a - z) ID(a4,short,unsigned, z - a)
ID(a5,short,unsigned, a * o) ID(a6,short,unsigned, o * a) ID(a7,short,unsigned, a / o) ID(a8,short,unsigned, a & m)
ID(a9,short,unsigned, z | a) ID(b1,short,unsigned, a ^ z) ID(b2,int,unsigned, (unsigned)a << z) ID(b3,int,unsigned, -(-(a + 0U)))
ID(b4,int,unsigned, ~~(a + 0U)) ID(b5,int,unsigned, (unsigned)a >> z) ID(b6,int,unsigned, (unsigned)a + z) ID(b7,long long,unsigned, (unsigned)a ^ z)
ID(b8,long long,int, (int)a + z) ID(b9,long long,int, (int)a ^ z) ID(c1,int,unsigned char, (unsigned char)(a ^ 0)) ID(c2,int,signed char, (signed char)(a | 0))
NI long long k1(void){ unsigned a = 0xFFFFFFFFu, b = 1; return (long long)(a + b); }
NI long long k2(void){ unsigned a = 0x80000000u; return (long long)(a * 2u); }
NI long long k3(void){ unsigned a = 1, b = 2; return (long long)(a - b); }
NI long long k4(int n){ unsigned a = 0xFFFFFFFFu, b = 1; if (n) b = 1; return (long long)(a + b); }
NI long long k5(void){ int s = -32768; return (long long)(0U ^ (short)s); }
int main(void){ volatile int v = -2; volatile long long w = 0x1FFFFFFFELL;
#define P(f,x) printf(#f " %lld\n", f(x));
 P(a1,v)P(a2,v)P(a3,v)P(a4,v)P(a5,v)P(a6,v)P(a7,v)P(a8,v)P(a9,v)P(b1,v)P(b2,v)P(b3,v)P(b4,v)P(b5,v)P(b6,v)P(b7,w)P(b8,w)P(b9,w)P(c1,v)P(c2,v)
 printf("%lld %lld %lld %lld %lld\n", k1(), k2(), k3(), k4(v), k5()); return 0; }
