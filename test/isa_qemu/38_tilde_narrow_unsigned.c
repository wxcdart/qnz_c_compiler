/* Sprint 460: ~ on unsigned char/short promotes to int: ~(unsigned char)1 is -2. */
#include <stdio.h>
__attribute__((noinline)) int a(unsigned char x){ return ~x; }
__attribute__((noinline)) int b(unsigned short x){ return ~x; }
__attribute__((noinline)) long long c(unsigned char x){ return ~x; }
__attribute__((noinline)) int d(void){ return ~((unsigned short)256); }
__attribute__((noinline)) int e(unsigned short x){ int y=~x; return y; }
__attribute__((noinline)) unsigned f(unsigned char x){ return ~x; }
__attribute__((noinline)) long long g(unsigned char x){ return -x; }
__attribute__((noinline)) int h(unsigned char x){ return -x; }
__attribute__((noinline)) int k(unsigned char x){ return !x; }
int main(void){ volatile unsigned char v=1; volatile unsigned short w=256; printf("%d %d %lld %d %d %u %lld %d %d\n",a(v),b(w),c(v),d(),e(w),f(v),g(v),h(v),k(v)); return 0;}
