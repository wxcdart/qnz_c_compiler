/* Rows with two runtime dimensions: parameters, row pointers, locals and
 * `sizeof` of a row at each depth (Sprint 1365). */
#include <stdio.h>

#define S(x) (int)sizeof(x)
static int f(int n, int m, int a[][n][m]) {
    int s = a[1][1][2] + S(a[0]) + S(a[0][0]) + *a[1][2] + *(*(*(a + 1) + 2) + 3) + (a[1] - a[0]) + (a[1][2] - a[1][0]);
    a[1][2][3] += 5; a[1][2][3]++; int *e = &a[1][2][3]; a++; return s * 1000 + *e + (*a)[2][3] + S(*a); }
static int g(int n, int m, int (*p)[n][m]) { p++; p += 0; int (*r)[m] = p[0]; r++; return p[0][1][2] + S(*p) + S((*p)[0]) + (*r)[1] + S(*r) + (int)(p - (p - 1)); }
static int h(int n, int m, int a[n][n][m]) { return a[n-1][n-1][m-1] + S(a[0]) + S(a[0][0]); }
static int k(int n, int m, int a[][3][m]) { return a[1][2][1] + S(a[0]) + S(a[0][0]); }
static void w(int n, int m, int (*p)[n][m]) { p[1][2][3] = 77; (*p)[0][0] = 9; ++p; p--; p[0][0][1] = 4; }
static void forms(int n, int m, int (*p)[n][m], int (*q)[m]) {
    printf("%d %d %d %d %d %d\n", S((*p)[0]), S(*(p + 1)), S(*(*p + 1)), S(*p[1]), S(*(q + 1)), S(**p));
    printf("%d %d %d %d\n", S((p[0])[1]), S((p + 1)[0]), S(*&p[0]), S((*p)[0][0]));
}
int main(void){ int n=3,m=4; int a[2][n][m]; for(int i=0;i<2;i++)for(int j=0;j<n;j++)for(int z=0;z<m;z++)a[i][j][z]=i*100+j*10+z;
 printf("%d %d %d %d %d %d %d\n", S(a), S(a[0]), S(a[0][0]), S(a[0][0][0]), g(n,m,a), a[1][2][3], (int)(&a[1] - &a[0]));
 printf("%d\n", f(n,m,a));
 int (*q)[n][m] = a; q++; printf("%d %d %d %d %d\n", (*q)[2][1], (int)(q - a), S(*q), S(q[0][1]), q[0][2][3]);
 w(n,m,a); printf("%d %d %d %d\n", a[1][2][3], a[0][0][0], a[0][0][1], h(2,m,a));
 int b[n][3][m]; for(int i=0;i<n*3*m;i++) (&b[0][0][0])[i]=i; printf("%d %d %d %d\n", k(n,m,b), S(b), S(b[1]), S(b[1][2]));
 long c[2][n][m][n]; c[1][2][3][2]=42; printf("%ld %d %d %d %d\n", c[1][2][3][2], S(c), S(c[1]), S(c[1][1]), S(c[1][1][1]));
 typedef short row_t[n][m]; row_t t[2], *tp = t; tp[1][2][3] = 6; printf("%d %d %d\n", t[1][2][3], S(*tp), S(t));
 forms(n,m,a,a[0]);
 return 0; }
