/* perf kernel: string scan, word count and checksum */
#include <stdio.h>
#include <stdlib.h>
__attribute__((noinline)) long scan(const char *s,int n,int sep){ long w=0,h=5381; int in=0; for(int i=0;i<n;i++){ char c=s[i]; h=h*33+c; if(c==sep){ in=0; } else if(!in){ in=1; w++; } } return w*1000003+h; }
int main(void){ int N=1<<20; char *s=malloc(N); for(int i=0;i<N;i++) s[i]=(i%11==0)?' ':'a'+i%26;
  long t=0; for(int r=0;r<120;r++) t+=scan(s,N,' '+(r&1)); printf("%ld\n",t); return 0; }
