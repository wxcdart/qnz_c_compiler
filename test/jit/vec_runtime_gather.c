/* Gather loads with a runtime trip count: results must match a scalar model for n from -2 to 39,
 * including destination aliasing the gathered array and scatter (stays scalar). */
#include <stdio.h>
__attribute__((noinline)) void g1(int*o,const int*s,const int*ix,int n){ for(int i=0;i<n;i++) o[i]=s[ix[i]]; }
__attribute__((noinline)) void g2(int*o,const int*s,const int*ix,int n){ for(int i=0;i<n;i++) o[i]=s[ix[i]]+1; }
__attribute__((noinline)) void gf(float*o,const float*s,const int*ix,int n){ for(int i=0;i<n;i++) o[i]=s[ix[i]]*2.0f; }
__attribute__((noinline)) void ga(int*a,const int*ix,int n){ for(int i=0;i<n;i++) a[i]=a[ix[i]]+1; }
__attribute__((noinline)) void sc(int*o,const int*s,const int*ix,int n){ for(int i=0;i<n;i++) o[ix[i]]=s[i]; }
int main(void){ int bad=0; for(int n=-2;n<40;n++){
 int s[64],ix[64],jx[64],o[64],r[64],a[64],b[64]; float fs[64],fo[64],fr[64];
 for(int i=0;i<64;i++){s[i]=i*5-17;ix[i]=(i*13+5)%64;jx[i]=i/2;o[i]=r[i]=-1;fs[i]=i;fo[i]=fr[i]=-1;a[i]=b[i]=i*3;}
 int e=n<0?0:n;
 g1(o,s,ix,n); for(int i=0;i<e;i++) r[i]=s[ix[i]]; for(int i=0;i<64;i++) bad|=o[i]!=r[i];
 for(int i=0;i<64;i++) o[i]=r[i]=-1; g2(o,s,ix,n); for(int i=0;i<e;i++) r[i]=s[ix[i]]+1; for(int i=0;i<64;i++) bad|=o[i]!=r[i];
 gf(fo,fs,ix,n); for(int i=0;i<e;i++) fr[i]=fs[ix[i]]*2.0f; for(int i=0;i<64;i++) bad|=fo[i]!=fr[i];
 ga(a,jx,n); {volatile int*vb=b; for(int i=0;i<e;i++) vb[i]=vb[jx[i]]+1;} /* volatile: the model must stay scalar; jx points back inside the vector */ for(int i=0;i<64;i++) bad|=a[i]!=b[i];
 for(int i=0;i<64;i++) o[i]=r[i]=-1; sc(o,s,ix,n); for(int i=0;i<e;i++) r[ix[i]]=s[i]; for(int i=0;i<64;i++) bad|=o[i]!=r[i];
 if(bad){printf("BAD n=%d\n",n);return 1;} }
 printf("ok\n"); return 0; }
