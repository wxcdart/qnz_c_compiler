/* Sprint 461: float/double +,- a long long on a 32-bit target was lowered as a 64-bit integer add (the float operand became 0). */
#include <stdio.h>
#include <string.h>
__attribute__((noinline)) float a(float p, long long q){ return p + q; }
__attribute__((noinline)) float b(float p, unsigned long long q){ return p + q; }
__attribute__((noinline)) float c(float p){ return p + (unsigned long long)32767LL; }
__attribute__((noinline)) float d(long long q){ return (float)q; }
__attribute__((noinline)) float e(unsigned long long q){ return (float)q; }
__attribute__((noinline)) double g(double p, unsigned long long q){ return p - q; }
__attribute__((noinline)) float h(long long q){ return -7.75e2f + q; }
int main(void){ volatile float f=1.5f; volatile long long l=1234567890123LL; volatile unsigned long long u=0xF000000000000001ull;
 float r[7]={a(f,l),b(f,u),c(f),d(l),e(u),(float)g(f,u),h(l)}; for(int i=0;i<7;i++){unsigned x; memcpy(&x,&r[i],4); printf("%08x\n",x);} return 0;}
