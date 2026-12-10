/* perf kernel: array of structs, field updates */
#include <stdio.h>
#include <stdlib.h>
typedef struct { long x,y; int id; int flags; } P;
__attribute__((noinline)) void step(P *p,int n){ for(int i=0;i<n;i++){ p[i].x+=p[i].y; p[i].y^=p[i].x>>3; if(p[i].flags&1) p[i].id++; } }
int main(void){ int N=1<<16; P *p=calloc(N,sizeof(P)); for(int i=0;i<N;i++){p[i].x=i;p[i].y=i*3;p[i].flags=i;}
  for(int r=0;r<1200;r++) step(p,N); long t=0; for(int i=0;i<N;i++) t+=p[i].x+p[i].y+p[i].id; printf("%ld\n",t); return 0; }
