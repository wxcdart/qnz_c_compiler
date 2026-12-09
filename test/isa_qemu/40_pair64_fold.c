/* Sprint 463: the optimizer folds constant 64-bit pair ops and drops identities (x+0, x*1, x-x, shifts by 0). */
#include <stdio.h>
typedef long long ll; typedef unsigned long long ull;
__attribute__((noinline)) ll id(ll x){ return x; }
int main(void){ volatile ll v=0x123456789abcdefLL; volatile ull u=0xF000000000000001ull; ll x=v; ull y=u;
 ll r[20];
 r[0]=0x1ffffffffLL+1LL; r[1]=5LL-0x300000000LL; r[2]=0x10000LL*0x30000LL*7; r[3]=0xF0F0F0F0F0LL&0xFFFF00FF00LL;
 r[4]=0x1LL|0x800000000LL; r[5]=-1LL^0x55LL; r[6]=~0x1234LL; r[7]=-(0x80000000LL);
 r[8]=1LL<<40; r[9]=(ll)(0x8000000000000000ull>>33); r[10]=(-0x400000000LL)>>3; r[11]=-100000000000LL/7; r[12]=-100000000000LL%7;
 r[13]=x+0; r[14]=x-0; r[15]=x*1; r[16]=x-x; r[17]=x^x; r[18]=(ll)((y|0)&~0ull)+(x<<0)+(x&0)+(x*0)+(x|~0LL);
 r[19]=(ll)((y>>0)+(ull)(x/1)) + (ll)(0xFFFFFFFFFFFFFFF0ull/16ull) + (ll)(0xFFFFFFFFFFFFFFF0ull%16ull);
 for(int i=0;i<20;i++) printf("%08x%08x\n",(unsigned)(r[i]>>32),(unsigned)r[i]); return (int)id(0);}
