/* Sprint 1000: local _Atomic long long on ILP32 was parsed as 32-bit
 * `long` (specifier sequence after _Atomic unconsumed) and inc/dec
 * used width-8 OP_ATOMIC_XADD with no pair result (rv32 SIGILL). */
#include <stdio.h>
_Atomic long long gall = (1LL<<60)+3;
int main(void){
  _Atomic long long a = (1LL<<60)+3;
  printf("init %lld\n",(long long)a);
  a += 1; printf("pluseq %lld\n",(long long)a);
  a++; printf("inc %lld\n",(long long)a);
  long long old = a++;
  printf("postinc old %lld now %lld\n",old,(long long)a);
  a = 5; printf("assign %lld\n",(long long)a);
  _Atomic unsigned long long u = 0xdeadbeefcafeULL;
  u += 1; printf("ull %llx\n",(unsigned long long)u);
  _Atomic(long long) p = (1LL<<60)+9;
  printf("paren %lld\n",(long long)p);
  gall += 1; printf("global %lld\n",(long long)gall);
  return 0;
}
