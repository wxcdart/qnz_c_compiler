/* perf kernel: qsort with a comparator callback */
#include <stdio.h>
#include <stdlib.h>
static int cmp(const void *a,const void *b){ long x=*(const long*)a,y=*(const long*)b; return x<y?-1:x>y; }
int main(void){ int N=300000; long *a=malloc(N*8); long t=0; for(int r=0;r<6;r++){ unsigned long s=88172645463325252UL+r;
  for(int i=0;i<N;i++){ s^=s<<13; s^=s>>7; s^=s<<17; a[i]=s%1000003; } qsort(a,N,8,cmp); t+=a[0]+a[N/2]+a[N-1]; } printf("%ld\n",t); return 0; }
