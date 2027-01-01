/* zero_rt soft-float helpers against the host FPU: random and edge operands,
 * bit for bit (any NaN matches any NaN). Built by ZeroCC, which links zero_rt. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <limits.h>
float __addsf3(float,float),__subsf3(float,float),__mulsf3(float,float),__divsf3(float,float),__truncdfsf2(double),__negsf2(float);
double __adddf3(double,double),__subdf3(double,double),__muldf3(double,double),__divdf3(double,double),__extendsfdf2(float),__negdf2(double);
int __fixdfsi(double),__fixsfsi(float); unsigned __fixunsdfsi(double),__fixunssfsi(float); long __fixdfdi(double),__fixsfdi(float); unsigned long __fixunsdfdi(double),__fixunssfdi(float); double __floatsidf(int),__floatunsidf(unsigned),__floatdidf(long),__floatundidf(unsigned long); float __floatsisf(int),__floatunsisf(unsigned),__floatdisf(long),__floatundisf(unsigned long);
int __eqdf2(double,double),__ltdf2(double,double),__ledf2(double,double),__gtdf2(double,double),__gedf2(double,double),__eqsf2(float,float),__ltsf2(float,float),__lesf2(float,float),__gtsf2(float,float),__gesf2(float,float);
static uint64_t s=88172645463325252ULL; static uint64_t rnd(void){s^=s<<13;s^=s>>7;s^=s<<17;return s;}
static uint64_t gd(void){uint64_t r=rnd(),k=rnd()%8; uint64_t e=(r>>52)&0x7ff; if(k==0)e=0; if(k==1)e=0x7ff; if(k==2)e=1023+(rnd()%70)-35; if(k==3)e=rnd()%3; if(k==4)e=1023-150+(rnd()%40); r=(r&~(0x7ffULL<<52))|(e<<52); if(rnd()%5==0) r&=~((1ULL<<(rnd()%52))-1); return r;}
static uint32_t gf(void){uint32_t r=rnd(),k=rnd()%8,e=(r>>23)&255; if(k==0)e=0; if(k==1)e=255; if(k==2)e=127+(rnd()%40)-20; if(k==3)e=rnd()%3; r=(r&~(255u<<23))|(e<<23); if(rnd()%5==0) r&=~((1u<<(rnd()%23))-1); return r;}
static int bad[32]; static const char*nm[32];
static void chkd(int i,const char*n,double a,double b,double x,double y){uint64_t u,v;memcpy(&u,&a,8);memcpy(&v,&b,8); nm[i]=n; if(u!=v && !(isnan(a)&&isnan(b))){ if(bad[i]++<2){uint64_t p,q;memcpy(&p,&x,8);memcpy(&q,&y,8);printf("%s(%016llx,%016llx)=%016llx want %016llx\n",n,(unsigned long long)p,(unsigned long long)q,(unsigned long long)u,(unsigned long long)v);} }}
static void chkf(int i,const char*n,float a,float b,double x,double y){chkd(i,n,(double)1,(double)1,0,0); uint32_t u,v;memcpy(&u,&a,4);memcpy(&v,&b,4); nm[i]=n; if(u!=v && !(isnan(a)&&isnan(b))){ if(bad[i]++<2) printf("%s(%a,%a)=%08x want %08x\n",n,x,y,u,v);}}
#define CMP(i,fn,cond,a,b) { nm[i]=#fn; if(!(cond) && bad[i]++<2) printf(#fn "(%a,%a) wrong\n",(double)a,(double)b); }
int main(void){ for(long n=0;n<200000;n++){ double x,y; uint64_t u=gd(),v=gd(); if(n%7==0)v=u; memcpy(&x,&u,8); memcpy(&y,&v,8); float p,q; uint32_t a=gf(),b=gf(); if(n%7==0)b=a; memcpy(&p,&a,4); memcpy(&q,&b,4);
 volatile double vx=x,vy=y; volatile float vp=p,vq=q;
 chkd(0,"adddf3",__adddf3(x,y),vx+vy,x,y); chkd(1,"subdf3",__subdf3(x,y),vx-vy,x,y); chkd(2,"muldf3",__muldf3(x,y),vx*vy,x,y); chkd(3,"divdf3",__divdf3(x,y),vx/vy,x,y); chkd(4,"extendsfdf2",__extendsfdf2(p),(double)vp,p,0);
 chkf(5,"addsf3",__addsf3(p,q),vp+vq,p,q); chkf(6,"subsf3",__subsf3(p,q),vp-vq,p,q); chkf(7,"mulsf3",__mulsf3(p,q),vp*vq,p,q); chkf(8,"divsf3",__divsf3(p,q),vp/vq,p,q); chkf(9,"truncdfsf2",__truncdfsf2(x),(float)vx,x,0);
 CMP(10,eqdf2,(__eqdf2(x,y)==0)==(x==y),x,y); CMP(11,ltdf2,(__ltdf2(x,y)<0)==(x<y),x,y); CMP(12,ledf2,(__ledf2(x,y)<=0)==(x<=y),x,y); CMP(13,gtdf2,(__gtdf2(x,y)>0)==(x>y),x,y); CMP(14,gedf2,(__gedf2(x,y)>=0)==(x>=y),x,y);
 CMP(15,eqsf2,(__eqsf2(p,q)==0)==(p==q),p,q); CMP(16,ltsf2,(__ltsf2(p,q)<0)==(p<q),p,q); CMP(17,lesf2,(__lesf2(p,q)<=0)==(p<=q),p,q); CMP(18,gtsf2,(__gtsf2(p,q)>0)==(p>q),p,q); CMP(19,gesf2,(__gesf2(p,q)>=0)==(p>=q),p,q);
 long li=(long)rnd()>>(rnd()%64); unsigned long ul=rnd()>>(rnd()%64); int si=(int)li; unsigned ui=(unsigned)ul;
 chkd(20,"floatsidf",__floatsidf(si),(double)si,si,0); chkd(21,"floatunsidf",__floatunsidf(ui),(double)ui,ui,0); chkd(22,"floatdidf",__floatdidf(li),(double)li,li,0); chkd(23,"floatundidf",__floatundidf(ul),(double)ul,ul,0);
 chkf(24,"floatsisf",__floatsisf(si),(float)si,si,0); chkf(25,"floatunsisf",__floatunsisf(ui),(float)ui,ui,0); chkf(26,"floatdisf",__floatdisf(li),(float)li,li,0); chkf(27,"floatundisf",__floatundisf(ul),(float)ul,ul,0);
 if(x>-2147483649.0&&x<2147483648.0) CMP(28,fixdfsi,__fixdfsi(x)==(int)vx,x,0); if(x>-1.0&&x<4294967296.0) CMP(29,fixunsdfsi,__fixunsdfsi(x)==(unsigned)vx,x,0); if(x>-9223372036854775808.0&&x<9223372036854775808.0) CMP(30,fixdfdi,__fixdfdi(x)==(long)vx,x,0); if(x>-1.0&&x<18446744073709551616.0) CMP(31,fixunsdfdi,__fixunsdfdi(x)==(unsigned long)vx,x,0);
 if(p>-2147483904.0f&&p<2147483648.0f) CMP(20,fixsfsi,__fixsfsi(p)==(int)vp,p,0);
 }
 for(int i=0;i<32;i++) if(nm[i]&&bad[i]) printf("FAIL %s %d\n",nm[i],bad[i]); int f=0; for(int i=0;i<32;i++) f+=bad[i]; printf("soft_float_helpers: %s\n", f?"FAIL":"PASS"); return f!=0; }
