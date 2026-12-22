/* Sprint 1002: __int128 bit-fields wider than 32 bits on ILP32
 * (wrong values 33/64, AArch32 SIGSEGV >=65, RISC-V32 SIGILL). */
#include <stdio.h>
struct A { unsigned __int128 a:20; unsigned c:5; };
struct B { unsigned __int128 a:32; unsigned c:5; };
struct C { unsigned __int128 a:33; unsigned c:5; };
struct D { unsigned __int128 a:64; unsigned c:5; };
struct E { unsigned __int128 a:65; unsigned c:5; };
struct F { __int128 a:70; unsigned c:5; };
struct G { unsigned x:3; unsigned __int128 a:40; unsigned c:5; };
int main(void){
  struct A a={0}; a.a=(1u<<19)+3; a.c=9; printf("A %llu %u\n",(unsigned long long)a.a,a.c);
  struct B b={0}; b.a=0xdeadbeefu; b.c=9; printf("B %llu %u\n",(unsigned long long)b.a,b.c);
  struct C c={0}; c.a=((unsigned __int128)1<<32)+3; c.c=9; printf("C %llu %u\n",(unsigned long long)c.a,c.c);
  struct D d={0}; d.a=((unsigned __int128)1<<63)+3; d.c=9; printf("D %llu %u\n",(unsigned long long)d.a,d.c);
  struct E e={0}; e.a=((unsigned __int128)1<<64)+3; e.c=9; printf("E hi %llu lo %llu %u\n",(unsigned long long)(e.a>>64),(unsigned long long)e.a,e.c);
  struct F f={-5,9}; printf("F hi %lld lo %lld %u\n",(long long)(f.a>>64),(long long)f.a,f.c);
  struct G g={5, ((unsigned __int128)1<<39)+7, 9};
  printf("G x %u a %llu c %u\n",g.x,(unsigned long long)g.a,g.c);
  e.a += 1; e.a++; printf("E inc lo %llu\n",(unsigned long long)e.a);
  return 0;
}
