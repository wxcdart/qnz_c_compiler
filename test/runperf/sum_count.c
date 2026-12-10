/* perf kernel: conditional sum and byte count loops */
#include <stdio.h>
#include <stdlib.h>
__attribute__((noinline)) long sum(long *a, long n, long k){ long s=0; for(long i=0;i<n;i++){ if(a[i]>k) s+=a[i]*2; } return s; }
__attribute__((noinline)) int cnt(unsigned char *p,int n,int ch){ int c=0; for(int i=0;i<n;i++) c+= (p[i]==ch); return c; }
int main(void){ int N=1<<20; long *a=malloc(N*8); unsigned char *p=malloc(N); for(int i=0;i<N;i++){a[i]=i%7;p[i]=i%3?'a':'b';}
  long r=0; for(int k=0;k<120;k++) r+=sum(a,N,3+k%2)+cnt(p,N,'a'+k%2); printf("%ld\n",r); return 0; }
