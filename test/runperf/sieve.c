/* perf kernel: sieve of Eratosthenes */
#include <stdio.h>
#include <string.h>
#define N 8000000
static unsigned char comp[N+1];
int main(void){ long total=0; for(int r=0;r<6;r++){ memset(comp,0,sizeof comp); int c=0;
  for(long i=2;i<=N;i++){ if(!comp[i]){ c++; for(long j=i*i;j<=N;j+=i) comp[j]=1; } } total+=c; } printf("%ld\n",total); return 0; }
