/* Old-style float parameters and default argument promotion through
 * prototype-less calls (Sprint 1603).
 * isa-ref-std: gnu17 */
#include <stdio.h>
typedef float F;
__attribute__((noinline)) int a(x) float x; { printf("%g %d ", x, (int)sizeof(x)); return 0; }
__attribute__((noinline)) double b(x,y,z) float x; int y; F z; { return x*100+y*10+z; }
__attribute__((noinline)) double c(x) float x; { x += 1; x++; return x; }
__attribute__((noinline)) double d(x) float x; { float *p = &x; *p *= 2; return *p + x; }
__attribute__((noinline)) double e(a,b,c,d,e,f,g,h,i,j) float a,b,c,d,e,f,g,h,i,j; { return a+b*2+c*3+d*4+e*5+f*6+g*7+h*8+i*9+j*10; }
__attribute__((noinline)) double f(char c_, short s, float x, unsigned char u);
double f(c_, s, x, u) char c_; short s; float x; unsigned char u; { return c_+s+x+u; }
__attribute__((noinline)) double g(float x);
double g(x) float x; { return x; }
__attribute__((noinline)) int h(x, y) float x; double y; { return x == y; }
static double i_(x) float x; { return x; }
__attribute__((noinline)) double n(x) float x; { double in(void) { return x * 3; } return in(); }
int main(void){ volatile float v=1.5f; volatile double w=0.1;
 a(v); printf("%g %g %g %g %g ", b(v,2,w), c(v), d(v), e(v,v,v,v,v,v,v,v,v,v), f(1,2,v,3));
 double (*fp)() = c; printf("%g %d %d %g %g %g\n", fp(v), g(w) - w > 0, h(w,w), i_(v), n(v), b(w,0,w)-w*100); return 0; }
