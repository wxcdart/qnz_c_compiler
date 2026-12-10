/* Sprint 466: the loop-idiom pass turned a strided store loop (j += i) into a memset of the whole range. Only a +1 step may become memset or memcpy. */
#include <stdio.h>
static unsigned char a[64], b[64], c[64]; static int x[64];
__attribute__((noinline)) int sieve(int n){ static unsigned char comp[200]; int cnt=0; for(int i=0;i<200;i++) comp[i]=0;
  for(long i=2;i<=n;i++){ if(!comp[i]){ cnt++; for(long j=i*i;j<=n;j+=i) comp[j]=1; } } return cnt; }
int main(void){ int n=60;
  for(int i=0;i<n;i++) a[i]=1;
  for(long i=0;i<n;i++) b[i]=a[i];
  for(int i=0;i<n;i++) x[i]=7;
  for(int i=0;i<n;i+=2) a[i]=0;
  for(int i=0;i<n;i+=3) b[i]=9;
  for(int i=0;i<n;i+=4) c[i]=5;
  long s=0; for(int i=0;i<64;i++) s+=a[i]*3+b[i]*5+c[i]*11+x[i];
  printf("%ld %d %d\n", s, sieve(100), sieve(199)); return 0; }
