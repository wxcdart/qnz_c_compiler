/* AArch64 C.10 through nested-function pointers and direct calls: 16-byte
 * aligned arguments start at an even register or an aligned stack slot.
 * isa-skip: aarch32 riscv32 (no __int128 on 32-bit targets). */
#include <stdio.h>
typedef struct { __attribute__((aligned(16))) long a; long b; } A16; typedef struct { long a,b; } __attribute__((aligned(16))) TA; typedef __int128 I;
int main(void){A16 s={3,4}; TA t={3,4}; I w=5; volatile long base=1000;
 long r1(long p,A16 x,long z){return base+p*10000+(x.a*10+x.b)*100+z;}
 long r7(long a,long b,long c,long d,long e,long f,long p,A16 x,long z){return base+p*10000+(x.a*10+x.b)*100+z;}
 long r9(long a,long b,long c,long d,long e,long f,long g,long h,long p,I x,long z){return base+p*10000+(long)x*100+z;}
 long i1(long p,I x,long z){return base+p*10000+(long)x*100+z;}
 long t1(long p,TA x,long z){return base+p*10000+(x.a*10+x.b)*100+z;}
 long (*p1)(long,A16,long)=r1; long (*p7)(long,long,long,long,long,long,long,A16,long)=r7; long (*p9)(long,long,long,long,long,long,long,long,long,I,long)=r9; long (*pi)(long,I,long)=i1; long (*pt)(long,TA,long)=t1;
 printf("%ld %ld %ld %ld %ld\n",p1(1,s,9),p7(1,2,3,4,5,6,7,s,9),p9(1,2,3,4,5,6,7,8,9,w,9),pi(1,w,9),pt(1,t,9));
 printf("%ld %ld %ld %ld %ld\n",r1(1,s,9),r7(1,2,3,4,5,6,7,s,9),r9(1,2,3,4,5,6,7,8,9,w,9),i1(1,w,9),t1(1,t,9));
 return 0;}
