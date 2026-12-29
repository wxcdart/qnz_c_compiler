/* Sprint 1412: long stays distinct from int (ILP32) and long long (LP64)
 * in _Generic, through every declaration form. */
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#define T(x) _Generic((x), int:"i", unsigned:"u", long:"l", unsigned long:"ul", long long:"ll", unsigned long long:"ull", default:"?")
typedef long L; typedef unsigned long long ULL;
struct S { long a; unsigned long b; long long c; L d; ULL e; __typeof__(1L) f; unsigned long *p; long g[2]; long x, y; L *q; } s;
long gl; unsigned long gu[2]; long long gll; unsigned long long gull;
static long rl(void){return 0;} static unsigned long rul(void){return 0;} long long rll(void){return 0;}
static void par(long a, unsigned long b, long long c, unsigned long long d, L e){ printf("p %s %s %s %s %s\n",T(a),T(b),T(c),T(d),T(e)); }
static void kr(a,b) long a; unsigned long b; { printf("kr %s %s\n",T(a),T(b)); }
int main(void){ long a=0,a2=0; unsigned long b=0; long long c=0; unsigned long long d=0; L e=0; ULL f=0; int i=0; unsigned u=0; static long sl; const long cl=0; long *pa=&a; __typeof__(a) ta=0; __auto_type au=1UL;
 printf("loc %s %s %s %s %s %s %s %s %s %s %s\n",T(a),T(a2),T(b),T(c),T(d),T(e),T(f),T(sl),T(cl),T(ta),T(au));
 printf("mem %s %s %s %s %s %s %s %s %s %s %s\n",T(s.a),T(s.b),T(s.c),T(s.d),T(s.e),T(s.f),T(*s.p),T(s.g[1]),T(s.y),T(*s.q),T((&s)->b));
 printf("glob %s %s %s %s %s\n",T(gl),T(gu[1]),T(gll),T(gull),T(*pa));
 printf("ret %s %s %s\n",T(rl()),T(rul()),T(rll()));
 printf("lit %s %s %s %s %s %s\n",T(1L),T(1UL),T(1LL),T(1ULL),T(0x80000000),T(5000000000));
 printf("cast %s %s %s %s\n",T((long)i),T((unsigned long)u),T((long long)a),T((L)i));
 printf("ar %s %s %s %s %s %s %s %s %s %s %s %s\n",T(a+i),T(a+u),T(b+i),T(c+a),T(c+b),T(d+a),T(a<<1),T(-a),T(~b),T(i?a:i),T(a*b),T(a&1));
 printf("sz %s %s %s %s %s\n",T(sizeof i),T((size_t)0),T((uint64_t)0),T((int64_t)0),T((uint32_t)0));
 par(1,2,3,4,5); kr(1L,2UL);
 printf("pd %s %d\n",T(pa-pa),(int)sizeof(pa-pa));
 printf("bt %d %d %d\n",__builtin_types_compatible_p(long,int),__builtin_types_compatible_p(long long,long),__builtin_types_compatible_p(unsigned long *, unsigned *));
 return 0; }
