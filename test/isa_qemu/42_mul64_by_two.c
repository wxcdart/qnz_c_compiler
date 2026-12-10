/* Sprint 465: a 64-bit multiply by the constant 2 becomes an add on 32-bit targets (and stays correct on every ISA). */
#include <stdio.h>
__attribute__((noinline)) long long m2(long long x){ return x * 2; }
__attribute__((noinline)) long long m2l(long long x){ return 2 * x; }
__attribute__((noinline)) unsigned long long m2u(unsigned long long x){ return x * 2u; }
int main(void){
  volatile long long v[] = {0, 1, -1, 0x7fffffffLL, 0x80000000LL, 0xffffffffLL, 0x123456789abcdefLL, -0x123456789abcdefLL, 0x4000000000000000LL};
  for (int i = 0; i < 9; i++) printf("%llx %llx %llx\n", (unsigned long long)m2(v[i]), (unsigned long long)m2l(v[i]), m2u((unsigned long long)v[i]));
  return 0; }
