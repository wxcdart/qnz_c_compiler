/* perf kernel: dense double matrix multiply */
#include <stdio.h>
#define N 160
static double A[N][N],B[N][N],C[N][N];
__attribute__((noinline)) void mm(void){ for(int i=0;i<N;i++) for(int j=0;j<N;j++){ double s=0; for(int k=0;k<N;k++) s+=A[i][k]*B[k][j]; C[i][j]=s; } }
int main(void){ for(int i=0;i<N;i++) for(int j=0;j<N;j++){A[i][j]=(i+j)%10;B[i][j]=(i*j)%7;}
  for(int r=0;r<40;r++) mm(); double t=0; for(int i=0;i<N;i++) for(int j=0;j<N;j++) t+=C[i][j]; printf("%.1f\n",t); return 0; }
