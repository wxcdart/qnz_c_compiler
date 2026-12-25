/* `extern` record objects declared before their definitions, used by value. */
#include <stdio.h>
#include <stdarg.h>
typedef struct { float x, y; } F2; typedef struct { double x, y; } D2; typedef struct { double d; } D1; typedef struct { float f; } F1;
typedef struct { long double l; } L1; typedef struct { char c; double d; } CD; typedef union { int i; float f; long long q; } U; typedef struct { char c[3]; } B3;
typedef struct { int m[12]; } Big; typedef struct { long long a, b; } LL; typedef int V4 __attribute__((vector_size(16)));
extern F2 f2; extern D2 d2; extern D1 d1; extern F1 f1; extern L1 l1; extern CD cd; extern U u; extern B3 b3; extern Big big; extern LL ll; extern V4 v4; extern F2 f2a[2];
#define S(n,T,expr) static double s##n(T s){return expr;}
S(f2,F2,s.x*10+s.y) S(d2,D2,s.x*10+s.y) S(d1,D1,s.d) S(f1,F1,s.f) S(l1,L1,(double)s.l) S(cd,CD,s.c*100+s.d) S(u,U,s.i) S(b3,B3,s.c[0]*100+s.c[2]) S(big,Big,s.m[0]*100+s.m[11]) S(ll,LL,s.a*100+s.b) S(v4,V4,s[0]*10+s[3])
static double late(int a,int b,int c,int d,int e,int f,int g,int h,int i, F2 x, D2 y, LL z, B3 w, Big q){return a+i+x.y+y.y+z.b+w.c[1]+q.m[11];}
static double var(int n, ...){va_list ap; va_start(ap,n); double r=0; F2 a=va_arg(ap,F2); D2 b=va_arg(ap,D2); B3 c=va_arg(ap,B3); Big d=va_arg(ap,Big); LL e=va_arg(ap,LL); U g=va_arg(ap,U); r=a.y+b.y*10+c.c[2]*100+d.m[11]*1000+e.b*100000+g.i*10000000.0; va_end(ap); return r;}
int main(void){ int k=1;
#define T(n,Ty) { Ty x = n, y; y = n; Ty z = k ? n : y; Ty w = (k++, n); struct { int p; Ty s; } st = { 1, n }; Ty arr[2] = { n, n }; printf(#n " %g %g %g %g %g %g %g %g\n", s##n(x), s##n(y), s##n(n), s##n(z), s##n(w), s##n(st.s), s##n(arr[1]), s##n(k?n:x)); fflush(stdout); }
T(f2,F2) T(d2,D2) T(d1,D1) T(f1,F1) T(l1,L1) T(cd,CD) T(u,U) T(b3,B3) T(big,Big) T(ll,LL)
printf("late %g\n", late(1,2,3,4,5,6,7,8,9,f2,d2,ll,b3,big)); (void)var;
F2 *p=f2a; printf("arr %g %g %g\n", sf2(f2a[1]), sf2(*f2a), sf2(p[1])); return 0; }
F2 f2={1,2}; D2 d2={3,4}; D1 d1={5}; F1 f1={6}; L1 l1={7}; CD cd={8,9}; U u={10}; B3 b3={{1,2,3}}; Big big={{1,2,3,4,5,6,7,8,9,10,11,12}}; LL ll={13,14}; V4 v4={1,2,3,4};
F2 f2a[2]={{1,2},{3,4}};
