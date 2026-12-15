/* Sprint 569 (found by the Sprint 567 NEON tranche): the unsigned-cast
 * abs-diff lane loop mis-vectorized at -O3. Unsigned diamond conds
 * (signed+6) reached OP_V128_CMP emitters that only implemented signed
 * compares: aarch64 fell back to equality (and its raw bases encoded
 * 16b/8h lanes, cmtst for EQ, facge for FP GE, while the text twin
 * emitted .4s/.2d), x86-64 emitted nothing for unsigned (mask temp
 * unwritten) and used dword compares at esz=8, riscv forwarded the CC
 * code to the __riscv_vms* builtin convention (0=eq/1=lt) and left
 * packed mask bits for the lane-mask select (whose raw vnot read v31
 * itself). All three now implement signed/unsigned/FP conds at
 * esz 4/8 in both twins; riscv expands the v0 mask to lane masks
 * (v0/v16/v31 reserved). Covers every cond x {u32,i32,f32,u64,i64,f64}
 * select diamonds plus the original abs-diff shape. */
#include <stdio.h>
typedef unsigned U4 __attribute__((vector_size(16)));
typedef int I4 __attribute__((vector_size(16)));
typedef unsigned long long U2 __attribute__((vector_size(16)));
typedef long long I2 __attribute__((vector_size(16)));
typedef float F4 __attribute__((vector_size(16)));
typedef double D2 __attribute__((vector_size(16)));
#define SEL4(name,T,cond) static T name(T a,T b){T r;for(int i=0;i<4;i++)r[i]=(a[i] cond b[i])?a[i]:b[i];return r;}
SEL4(u4lt,U4,<) SEL4(u4le,U4,<=) SEL4(u4gt,U4,>) SEL4(u4ge,U4,>=) SEL4(u4eq,U4,==) SEL4(u4ne,U4,!=)
SEL4(i4lt,I4,<) SEL4(i4le,I4,<=) SEL4(i4gt,I4,>) SEL4(i4ge,I4,>=) SEL4(i4eq,I4,==) SEL4(i4ne,I4,!=)
SEL4(f4lt,F4,<) SEL4(f4le,F4,<=) SEL4(f4gt,F4,>) SEL4(f4ge,F4,>=) SEL4(f4eq,F4,==) SEL4(f4ne,F4,!=)
#define SEL2(name,T,cond) static T name(T a,T b){T r;for(int i=0;i<2;i++)r[i]=(a[i] cond b[i])?a[i]:b[i];return r;}
SEL2(u2lt,U2,<) SEL2(u2le,U2,<=) SEL2(u2gt,U2,>) SEL2(u2ge,U2,>=) SEL2(u2eq,U2,==) SEL2(u2ne,U2,!=)
SEL2(i2lt,I2,<) SEL2(i2le,I2,<=) SEL2(i2gt,I2,>) SEL2(i2ge,I2,>=)
SEL2(d2lt,D2,<) SEL2(d2le,D2,<=) SEL2(d2gt,D2,>) SEL2(d2ge,D2,>=) SEL2(d2eq,D2,==) SEL2(d2ne,D2,!=)
static int cmp_u(unsigned a,unsigned b,int op){switch(op){case 0:return a<b;case 1:return a<=b;case 2:return a>b;case 3:return a>=b;case 4:return a==b;default:return a!=b;}}
static int cmp_i(int a,int b,int op){switch(op){case 0:return a<b;case 1:return a<=b;case 2:return a>b;case 3:return a>=b;case 4:return a==b;default:return a!=b;}}
static int cmp_f(float a,float b,int op){switch(op){case 0:return a<b;case 1:return a<=b;case 2:return a>b;case 3:return a>=b;case 4:return a==b;default:return a!=b;}}
static int cmp_u2(unsigned long long a,unsigned long long b,int op){switch(op){case 0:return a<b;case 1:return a<=b;case 2:return a>b;case 3:return a>=b;case 4:return a==b;default:return a!=b;}}
static int cmp_i2(long long a,long long b,int op){switch(op){case 0:return a<b;case 1:return a<=b;case 2:return a>b;case 3:return a>=b;default:return a>=b;}}
static int cmp_d(double a,double b,int op){switch(op){case 0:return a<b;case 1:return a<=b;case 2:return a>b;case 3:return a>=b;case 4:return a==b;default:return a!=b;}}
int main(void){int bad=0;
 U4 ua={0u,3000000000u,5u,0x80000000u},ub={7u,1u,4000000000u,0x80000000u};
 U4(*uf[6])(U4,U4)={u4lt,u4le,u4gt,u4ge,u4eq,u4ne};
 for(int k=0;k<6;k++){U4 r=uf[k](ua,ub);for(int i=0;i<4;i++){unsigned e=cmp_u(ua[i],ub[i],k)?ua[i]:ub[i];if(r[i]!=e){printf("u4 op%d lane%d got %u want %u\n",k,i,r[i],e);bad=1;}}}
 I4 ia={-5,10,-2147483647,7},ib={3,-20,5,7};
 I4(*inf[6])(I4,I4)={i4lt,i4le,i4gt,i4ge,i4eq,i4ne};
 for(int k=0;k<6;k++){I4 r=inf[k](ia,ib);for(int i=0;i<4;i++){int e=cmp_i(ia[i],ib[i],k)?ia[i]:ib[i];if(r[i]!=e){printf("i4 op%d lane%d got %d want %d\n",k,i,r[i],e);bad=1;}}}
 F4 fa={-1.5f,2.5f,0.0f,7.0f},fb={3.5f,-2.5f,0.0f,6.0f};
 F4(*ff[6])(F4,F4)={f4lt,f4le,f4gt,f4ge,f4eq,f4ne};
 for(int k=0;k<6;k++){F4 r=ff[k](fa,fb);for(int i=0;i<4;i++){float e=cmp_f(fa[i],fb[i],k)?fa[i]:fb[i];if(r[i]!=e){printf("f4 op%d lane%d got %f want %f\n",k,i,(double)r[i],(double)e);bad=1;}}}
 U2 u2a={0ull,0xF000000000000000ull},u2b={7ull,0x8000000000000000ull};
 U2(*u2f[6])(U2,U2)={u2lt,u2le,u2gt,u2ge,u2eq,u2ne};
 for(int k=0;k<6;k++){U2 r=u2f[k](u2a,u2b);for(int i=0;i<2;i++){unsigned long long e=cmp_u2(u2a[i],u2b[i],k)?u2a[i]:u2b[i];if(r[i]!=e){printf("u2 op%d lane%d got %llu want %llu\n",k,i,r[i],e);bad=1;}}}
 I2 i2a={-5ll,9000000000ll},i2b={3ll,-9000000000ll};
 I2(*i2f[4])(I2,I2)={i2lt,i2le,i2gt,i2ge};
 for(int k=0;k<4;k++){I2 r=i2f[k](i2a,i2b);for(int i=0;i<2;i++){long long e=cmp_i2(i2a[i],i2b[i],k)?i2a[i]:i2b[i];if(r[i]!=e){printf("i2 op%d lane%d got %lld want %lld\n",k,i,r[i],e);bad=1;}}}
 D2 da={-1.5,2.5},db={3.5,-2.5};
 D2(*df[6])(D2,D2)={d2lt,d2le,d2gt,d2ge,d2eq,d2ne};
 for(int k=0;k<6;k++){D2 r=df[k](da,db);for(int i=0;i<2;i++){double e=cmp_d(da[i],db[i],k)?da[i]:db[i];if(r[i]!=e){printf("d2 op%d lane%d got %f want %f\n",k,i,r[i],e);bad=1;}}}
 { U4 a={0u,3000000000u,5u,0x80000000u},b={7u,1u,4000000000u,0x7fffffffu},r;
   for(int i=0;i<4;i++) r[i]=(a[i]>b[i])?(a[i]-b[i]):(b[i]-a[i]);
   unsigned e[4]={7u,2999999999u,3999999995u,1u};
   for(int i=0;i<4;i++) if(r[i]!=e[i]){printf("absdiff lane%d got %u want %u\n",i,r[i],e[i]);bad=1;} }
 printf(bad?"BAD\n":"all ok\n");return bad;}
