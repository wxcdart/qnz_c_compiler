/* perf kernel: 64-bit mixing hash (xorshift, multiply, rotate) */
#include <stdio.h>
typedef unsigned long u64;
__attribute__((noinline)) u64 mix(u64 h,u64 n){ for(u64 i=0;i<n;i++){ h^=i; h*=0x9E3779B97F4A7C15UL; h=(h<<27)|(h>>37); h^=h>>31; } return h; }
int main(void){ printf("%lu\n", mix(1,150000000UL)); return 0; }
