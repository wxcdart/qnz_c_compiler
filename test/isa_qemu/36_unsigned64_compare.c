/* Sprint 458: unsigned 64-bit compares with the top bit set (aarch64 used signed condition codes). */
#include <stdio.h>
#include <stdint.h>
__attribute__((noinline)) int lt(uint64_t a,uint64_t b){return a<b;}
__attribute__((noinline)) int le(uint64_t a,uint64_t b){return a<=b;}
__attribute__((noinline)) int gt(uint64_t a,uint64_t b){return a>b;}
__attribute__((noinline)) int ge(uint64_t a,uint64_t b){return a>=b;}
__attribute__((noinline)) int blt(uint64_t a,uint64_t b){if(a<b)return 1;return 0;}
__attribute__((noinline)) int bgt(uint64_t a,uint64_t b){if(a>b)return 1;return 0;}
__attribute__((noinline)) int bge(uint64_t a,uint64_t b){if(a>=b)return 1;return 0;}
__attribute__((noinline)) int ble(uint64_t a,uint64_t b){if(a<=b)return 1;return 0;}
__attribute__((noinline)) int ltu(uint32_t a,uint32_t b){return a<b;}
__attribute__((noinline)) int ltl(unsigned long a,unsigned long b){return a<b;}
__attribute__((noinline)) int ltp(uintptr_t a,uintptr_t b){return (char*)a<(char*)b;}
int main(void){
  volatile uint64_t v[]={0,1,5,0x7fffffffffffffffull,0x8000000000000000ull,0xff5d3b2000000000ull,0xffffffffffffffffull};
  int n=7;
  for(int i=0;i<n;i++)for(int j=0;j<n;j++){uint64_t a=v[i],b=v[j];
    printf("%d%d %d%d%d%d %d%d%d%d %d%d%d\n",i,j,lt(a,b),le(a,b),gt(a,b),ge(a,b),blt(a,b),bgt(a,b),bge(a,b),ble(a,b),ltu((uint32_t)a,(uint32_t)b),ltl(a,b),ltp((uintptr_t)a,(uintptr_t)b));}
  volatile double big=9e9, b2=5e9; printf("%.1f %.1f %.0f\n",big,b2,1e12);
  return 0;}
