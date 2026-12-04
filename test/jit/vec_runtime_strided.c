/* Strided loops with a runtime trip count: results must match a scalar model for n from -2 to 39. */
#include <stdio.h>
__attribute__((noinline)) void ld2(int*o,const int*a,int n){ for(int i=0;i<n;i++) o[i]=a[2*i]+1; }
__attribute__((noinline)) void st2(int*o,const int*a,int n){ for(int i=0;i<n;i++) o[2*i]=a[i]+1; }
__attribute__((noinline)) void st3(int*o,const int*a,int n){ for(int i=0;i<n;i++) o[3*i]=a[i]*2; }
__attribute__((noinline)) void ldo(float*o,const float*a,int n){ for(int i=0;i<n;i++) o[i]=a[4*i]+a[4*i+1]; }
int main(){ int bad=0; for(int n=-2;n<40;n++){ int a[200],o[200],r[200]; float fa[200],fo[200],fr[200];
 for(int i=0;i<200;i++){a[i]=i*3-7;o[i]=r[i]=-1;fa[i]=i;fo[i]=fr[i]=-1;}
 int e=n<0?0:n;
 ld2(o,a,n); for(int i=0;i<e;i++) r[i]=a[2*i]+1; for(int i=0;i<200;i++) bad|=o[i]!=r[i];
 for(int i=0;i<200;i++) o[i]=r[i]=-1; st2(o,a,n); for(int i=0;i<e;i++) r[2*i]=a[i]+1; for(int i=0;i<200;i++) bad|=o[i]!=r[i];
 for(int i=0;i<200;i++) o[i]=r[i]=-1; st3(o,a,n); for(int i=0;i<e;i++) r[3*i]=a[i]*2; for(int i=0;i<200;i++) bad|=o[i]!=r[i];
 ldo(fo,fa,n); for(int i=0;i<e;i++) fr[i]=fa[4*i]+fa[4*i+1]; for(int i=0;i<200;i++) bad|=fo[i]!=fr[i];
 if(bad){printf("BAD n=%d\n",n);return 1;} }
 printf("ok\n"); return 0; }
