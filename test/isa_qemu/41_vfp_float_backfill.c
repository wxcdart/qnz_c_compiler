/* Sprint 464: aarch32 hard-float passes floats by the AAPCS-VFP rules (a float back-fills a free s register), and a FP spill access in a big frame must not clobber the address register. */
#include <stdio.h>
#include <string.h>
__attribute__((noinline)) float a(float x, float y, double z, float w){ return x*1 + y*10 + (float)z*100 + w*1000; }
__attribute__((noinline)) float b(double d0, float f1, double d2, float f3, float f4){ return (float)d0 + f1*2 + (float)d2*3 + f3*4 + f4*5; }
__attribute__((noinline)) double c(short p0, double p1, long long p4, float p5, double p3, float p8){ return p0 + p1 * 3 + p4 + p5 * 5 + p3 * 7 + p8 * 11; }
__attribute__((noinline)) float e(float p, int k, float q){ return p - q * k; }
static void pf(float v){ unsigned u; memcpy(&u,&v,4); printf("%08x\n",u); }
int main(void){
  volatile float f1=1.5f,f2=2.25f,f3=-3.5f,f4=7.0f; volatile double d1=0.125,d2=-9.75;
  volatile short s=-3; volatile long long ll=-123456789012LL; 
  float big[600]; volatile int i=0; for(i=0;i<600;i++) big[i]=(float)i; /* big frame: FP spills past 1020 bytes */
  pf(a(f1,f2,d1,f3)); pf(b(d1,f1,d2,f2,f3)); pf((float)c(s,d1,ll,f1,d2,f4)); pf(e(f1,5,f2)); pf(big[599]+a(f4,f3,d2,f1));
  return 0; }
