/* Sprint 1418 coverage: auto-vectorizer shapes the other
 * test/rvv_qemu files do not exercise -- runtime splats (1410),
 * const/runtime div/mod, gather/scatter, unsigned/FP/eq/const
 * diamonds, reductions, strided load/store, stencil, shifts,
 * bitwise, i64/FP arith, byte/short ops, down-count/step-2,
 * nested/collapse, int<->FP conversions, in-place, two stores.
 * Several shapes stay scalar on RVV today (gather, reductions,
 * i64/FP diamonds); the checks pin semantics either way, at
 * runtime sizes incl. negative/zero/tails. This probe found the
 * indexed-scatter SIGILL, negated-diamond and fixed-128 byte/short
 * runtime-splat (e32-lane vlse) bugs fixed in
 * Sprint 1418 (see rvv_autovec_indexed_scatter.c and
 * rvv_autovec_neg_diamond.c). Runs -O0..-O3, with/without
 * -mrvv, VLEN 128/256/512. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
static int fails;
#define CK(c) do{if(!(c)){fails++; if(fails<20)printf("FAIL %d %s\n",__LINE__,#c);}}while(0)
#define N 300
static int32_t a[N],b[N],o[N],idx[N];
static uint32_t ua[N],ub[N],uo[N];
static int64_t la[N],lb[N],lo[N];
static float fa[N],fb[N],fo[N];
static double da[N],db[N],dout[N];
static int16_t sa[N],so[N];
static uint8_t ca[N],co[N];
__attribute__((noinline)) void rt_splat(int n,int k){for(int i=0;i<n;i++)o[i]=a[i]*k+1;}
__attribute__((noinline)) void rt_splat_fill(int n,int k){for(int i=0;i<n;i++)o[i]=k;}
__attribute__((noinline)) void rt_splat_byte(int n,int k){for(int i=0;i<n;i++)co[i]=(uint8_t)(ca[i]+k);}
__attribute__((noinline)) void rt_splat_short(int n,int k){for(int i=0;i<n;i++)so[i]=(int16_t)(sa[i]+k);}
__attribute__((noinline)) void rt_splat64(int n,long k){for(int i=0;i<n;i++)lo[i]=la[i]+k;}
__attribute__((noinline)) void divc(int n){for(int i=0;i<n;i++)o[i]=a[i]/7;}
__attribute__((noinline)) void modc(int n){for(int i=0;i<n;i++)o[i]=a[i]%7;}
__attribute__((noinline)) void udivc(int n){for(int i=0;i<n;i++)uo[i]=ua[i]/7u;}
__attribute__((noinline)) void divrt(int n,int k){for(int i=0;i<n;i++)o[i]=a[i]/k;}
__attribute__((noinline)) void modrt(int n,int k){for(int i=0;i<n;i++)o[i]=a[i]%k;}
__attribute__((noinline)) void gather(int n){for(int i=0;i<n;i++)o[i]=a[idx[i]]+1;}
__attribute__((noinline)) void scatter(int n){for(int i=0;i<n;i++)o[idx[i]]=a[i]+2;}
__attribute__((noinline)) void cond_u(int n){for(int i=0;i<n;i++)uo[i]=ua[i]>ub[i]?ua[i]:ub[i];}
__attribute__((noinline)) void cond_f(int n){for(int i=0;i<n;i++)fo[i]=fa[i]>fb[i]?fa[i]:fb[i];}
__attribute__((noinline)) void cond_d(int n){for(int i=0;i<n;i++)dout[i]=da[i]<db[i]?da[i]:db[i];}
__attribute__((noinline)) void cond_eq(int n){for(int i=0;i<n;i++)o[i]=a[i]==b[i]?a[i]:-a[i];}
__attribute__((noinline)) void cond_const(int n){for(int i=0;i<n;i++)o[i]=a[i]>0?a[i]:0;}
__attribute__((noinline)) int red_sum(int n){int s=0;for(int i=0;i<n;i++)s+=a[i];return s;}
__attribute__((noinline)) int red_min(int n){int s=a[0];for(int i=1;i<n;i++)if(a[i]<s)s=a[i];return s;}
__attribute__((noinline)) int red_max(int n){int s=a[0];for(int i=1;i<n;i++)if(a[i]>s)s=a[i];return s;}
__attribute__((noinline)) float red_fsum(int n){float s=0;for(int i=0;i<n;i++)s+=fa[i];return s;}
__attribute__((noinline)) double red_dsum(int n){double s=0;for(int i=0;i<n;i++)s+=da[i];return s;}
__attribute__((noinline)) long red_lsum(int n){long s=0;for(int i=0;i<n;i++)s+=la[i];return s;}
__attribute__((noinline)) unsigned red_usum(int n){unsigned s=0;for(int i=0;i<n;i++)s+=ua[i];return s;}
__attribute__((noinline)) void strided_store(int n){for(int i=0;i<n;i++)o[2*i]=a[i]+1;}
__attribute__((noinline)) void strided3(int n){for(int i=0;i<n;i++)o[i]=a[3*i]-b[i];}
__attribute__((noinline)) void stencil(int n){for(int i=1;i<n;i++)o[i]=a[i-1]+a[i];}
__attribute__((noinline)) void shifts(int n){for(int i=0;i<n;i++)o[i]=(a[i]<<3)|(a[i]>>2);}
__attribute__((noinline)) void ushift(int n){for(int i=0;i<n;i++)uo[i]=(ua[i]>>3)^(ua[i]<<1);}
__attribute__((noinline)) void bitwise(int n){for(int i=0;i<n;i++)o[i]=(a[i]&b[i])|(a[i]^~b[i]);}
__attribute__((noinline)) void negabs(int n){for(int i=0;i<n;i++)o[i]=a[i]<0?-a[i]:a[i];}
__attribute__((noinline)) void i64arith(int n){for(int i=0;i<n;i++)lo[i]=la[i]*lb[i]-la[i];}
__attribute__((noinline)) void fdiv(int n){for(int i=0;i<n;i++)fo[i]=fa[i]/fb[i];}
__attribute__((noinline)) void ddiv(int n){for(int i=0;i<n;i++)dout[i]=da[i]/db[i];}
__attribute__((noinline)) void fneg(int n){for(int i=0;i<n;i++)fo[i]=-fa[i]+fb[i];}
__attribute__((noinline)) void byteops(int n){for(int i=0;i<n;i++)co[i]=(uint8_t)(ca[i]*3+1);}
__attribute__((noinline)) void shortops(int n){for(int i=0;i<n;i++)so[i]=(int16_t)(sa[i]*sa[i]+sa[i]);}
__attribute__((noinline)) void mul32(int n){for(int i=0;i<n;i++)o[i]=a[i]*b[i];}
__attribute__((noinline)) void downcount(int n){for(int i=n-1;i>=0;i--)o[i]=a[i]+9;}
__attribute__((noinline)) void step2(int n){for(int i=0;i<n;i+=2)o[i]=a[i]+5;}
__attribute__((noinline)) void nested(int n,int m){for(int i=0;i<n;i++)for(int j=0;j<m;j++)o[i*m+j]=a[i*m+j]+i;}
__attribute__((noinline)) void collapse_rt(int n,int m){for(int i=0;i<n;i++)for(int j=0;j<m;j++)o[i*16+j]=a[i*16+j]*2;}
__attribute__((noinline)) void conv_i2f(int n){for(int i=0;i<n;i++)fo[i]=(float)a[i];}
__attribute__((noinline)) void conv_f2i(int n){for(int i=0;i<n;i++)o[i]=(int)fa[i];}
__attribute__((noinline)) void conv_i2d(int n){for(int i=0;i<n;i++)dout[i]=(double)a[i];}
__attribute__((noinline)) void conv_d2i(int n){for(int i=0;i<n;i++)o[i]=(int)da[i];}
__attribute__((noinline)) void conv_u2f(int n){for(int i=0;i<n;i++)fo[i]=(float)ua[i];}
__attribute__((noinline)) void conv_f2u(int n){for(int i=0;i<n;i++)uo[i]=(unsigned)fa[i];}
__attribute__((noinline)) void in_place(int n){for(int i=0;i<n;i++)o[i]=o[i]*2+a[i];}
__attribute__((noinline)) void two_store(int n){for(int i=0;i<n;i++){o[i]=a[i]+1;uo[i]=ua[i]+2;}}
int main(void){
 for(int i=0;i<N;i++){a[i]=i*37-4000;b[i]=100-i*3;ua[i]=(uint32_t)(i*2654435761u>>8);ub[i]=(uint32_t)(i*97+5);
  la[i]=i*1000003L-5000000;lb[i]=i-100;fa[i]=i*0.5f-20;fb[i]=1.0f+i*0.25f;da[i]=i*0.125-5;db[i]=2.0+i*0.5;
  sa[i]=(int16_t)(i*13-1200);ca[i]=(uint8_t)(i*7);idx[i]=(i*53)%97;}
 static const int sizes[]={-2,0,1,2,3,4,5,7,8,9,15,16,17,31,32,33,63,64,65,97,100,128,257};
 for(unsigned s=0;s<sizeof(sizes)/sizeof(sizes[0]);s++){int n=sizes[s];int m=n>0?n:0;
  rt_splat(n,3);for(int i=0;i<m;i++)CK(o[i]==a[i]*3+1);
  rt_splat(n,-7);for(int i=0;i<m;i++)CK(o[i]==a[i]*-7+1);
  rt_splat_fill(n,42);for(int i=0;i<m;i++)CK(o[i]==42);
  rt_splat_byte(n,200);for(int i=0;i<m;i++)CK(co[i]==(uint8_t)(ca[i]+200));
  rt_splat_short(n,30000);for(int i=0;i<m;i++)CK(so[i]==(int16_t)(sa[i]+30000));
  rt_splat64(n,123456789L);for(int i=0;i<m;i++)CK(lo[i]==la[i]+123456789L);
  divc(n);for(int i=0;i<m;i++)CK(o[i]==a[i]/7);
  modc(n);for(int i=0;i<m;i++)CK(o[i]==a[i]%7);
  udivc(n);for(int i=0;i<m;i++)CK(uo[i]==ua[i]/7u);
  divrt(n,7);for(int i=0;i<m;i++)CK(o[i]==a[i]/7);
  divrt(n,-3);for(int i=0;i<m;i++)CK(o[i]==a[i]/-3);
  modrt(n,7);for(int i=0;i<m;i++)CK(o[i]==a[i]%7);
  modrt(n,-3);for(int i=0;i<m;i++)CK(o[i]==a[i]%-3);
  if(m<=97){gather(n);for(int i=0;i<m;i++)CK(o[i]==a[idx[i]]+1);}
  cond_u(n);for(int i=0;i<m;i++)CK(uo[i]==(ua[i]>ub[i]?ua[i]:ub[i]));
  cond_f(n);for(int i=0;i<m;i++)CK(fo[i]==(fa[i]>fb[i]?fa[i]:fb[i]));
  cond_d(n);for(int i=0;i<m;i++)CK(dout[i]==(da[i]<db[i]?da[i]:db[i]));
  cond_eq(n);for(int i=0;i<m;i++)CK(o[i]==(a[i]==b[i]?a[i]:-a[i]));
  cond_const(n);for(int i=0;i<m;i++)CK(o[i]==(a[i]>0?a[i]:0));
  {int want=0;for(int i=0;i<m;i++)want+=a[i];CK(red_sum(n)==want);}
  if(m>0){int mn=a[0],mx=a[0];for(int i=1;i<m;i++){if(a[i]<mn)mn=a[i];if(a[i]>mx)mx=a[i];}CK(red_min(n)==mn);CK(red_max(n)==mx);}
  {float want=0;for(int i=0;i<m;i++)want+=fa[i];float got=red_fsum(n);float d=got-want;if(d<0)d=-d;CK(d<0.01f*(m+1));}
  {double want=0;for(int i=0;i<m;i++)want+=da[i];double got=red_dsum(n);double d=got-want;if(d<0)d=-d;CK(d<0.001*(m+1));}
  {long want=0;for(int i=0;i<m;i++)want+=la[i];CK(red_lsum(n)==want);}
  {unsigned want=0;for(int i=0;i<m;i++)want+=ua[i];CK(red_usum(n)==want);}
  if(m<=100){for(int i=0;i<N;i++)o[i]=-99;strided_store(n);for(int i=0;i<m;i++)CK(o[2*i]==a[i]+1);}
  if(m<=97){strided3(n);for(int i=0;i<m;i++)CK(o[i]==a[3*i]-b[i]);}
  stencil(n);for(int i=1;i<m;i++)CK(o[i]==a[i-1]+a[i]);
  shifts(n);for(int i=0;i<m;i++)CK(o[i]==((a[i]<<3)|(a[i]>>2)));
  ushift(n);for(int i=0;i<m;i++)CK(uo[i]==((ua[i]>>3)^(ua[i]<<1)));
  bitwise(n);for(int i=0;i<m;i++)CK(o[i]==((a[i]&b[i])|(a[i]^~b[i])));
  negabs(n);for(int i=0;i<m;i++)CK(o[i]==(a[i]<0?-a[i]:a[i]));
  i64arith(n);for(int i=0;i<m;i++)CK(lo[i]==la[i]*lb[i]-la[i]);
  fdiv(n);for(int i=0;i<m;i++)CK(fo[i]==fa[i]/fb[i]);
  ddiv(n);for(int i=0;i<m;i++)CK(dout[i]==da[i]/db[i]);
  fneg(n);for(int i=0;i<m;i++)CK(fo[i]==-fa[i]+fb[i]);
  byteops(n);for(int i=0;i<m;i++)CK(co[i]==(uint8_t)(ca[i]*3+1));
  shortops(n);for(int i=0;i<m;i++)CK(so[i]==(int16_t)(sa[i]*sa[i]+sa[i]));
  mul32(n);for(int i=0;i<m;i++)CK(o[i]==a[i]*b[i]);
  downcount(n);for(int i=0;i<m;i++)CK(o[i]==a[i]+9);
  for(int i=0;i<N;i++)o[i]=-99;step2(n);for(int i=0;i<m;i+=2)CK(o[i]==a[i]+5);
  conv_i2f(n);for(int i=0;i<m;i++)CK(fo[i]==(float)a[i]);
  conv_f2i(n);for(int i=0;i<m;i++)CK(o[i]==(int)fa[i]);
  conv_i2d(n);for(int i=0;i<m;i++)CK(dout[i]==(double)a[i]);
  conv_d2i(n);for(int i=0;i<m;i++)CK(o[i]==(int)da[i]);
  conv_u2f(n);for(int i=0;i<m;i++)CK(fo[i]==(float)ua[i]);
  conv_f2u(n);for(int i=0;i<m;i++){if(fa[i]>=0)CK(uo[i]==(unsigned)fa[i]);}
  for(int i=0;i<m;i++)o[i]=i;in_place(n);for(int i=0;i<m;i++)CK(o[i]==i*2+a[i]);
  two_store(n);for(int i=0;i<m;i++){CK(o[i]==a[i]+1);CK(uo[i]==ua[i]+2);}
 }
 /* scatter with unique idx */
 {for(int i=0;i<N;i++){o[i]=-99;idx[i]=(i*37)%64;}
  /* duplicates: last wins scalar; just check range/no crash via unique perm */
  for(int i=0;i<64;i++)idx[i]=(i*37)%64;
  scatter(64);for(int i=0;i<64;i++)CK(o[idx[i]]==a[i]+2);}
 nested(7,13);for(int i=0;i<7;i++)for(int j=0;j<13;j++)CK(o[i*13+j]==a[i*13+j]+i);
 nested(16,16);for(int i=0;i<16;i++)for(int j=0;j<16;j++)CK(o[i*16+j]==a[i*16+j]+i);
 collapse_rt(5,11);for(int i=0;i<5;i++)for(int j=0;j<11;j++)CK(o[i*16+j]==a[i*16+j]*2);
 collapse_rt(0,11);collapse_rt(5,0);collapse_rt(-1,11);
 printf("autovec fails=%d\n",fails);return fails?1:0;
}
