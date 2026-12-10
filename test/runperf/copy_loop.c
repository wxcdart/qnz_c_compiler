/* perf kernel: element copy and scale with a stride */
#include <stdio.h>
#include <stdlib.h>
__attribute__((noinline)) void scale(int *d,const int *s,int n,int k){ for(int i=0;i<n;i++) d[i]=s[i]*k+1; }
int main(void){ int N=1<<20; int *s=malloc(N*4),*d=malloc(N*4); for(int i=0;i<N;i++) s[i]=i;
  long t=0; for(int r=0;r<400;r++){ scale(d,s,N,r&7); t+=d[N-1]+d[r]; } printf("%ld\n",t); return 0; }
