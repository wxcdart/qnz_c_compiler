/* Sprint 1571: GNU __real__/__imag__ on real operands (glibc <tgmath.h> below
 * GCC 8 uses them). */
#include <stdio.h>
static double inf(void){ return 1.0/0.0; }
int main(void){ double d=2.5; int i=7; float f=1.5f; long double l=3.5L; long long q=5000000000LL; char ch='a';
 printf("%g %g %d %d %g %g\n",__real__ d,__imag__ d,__real__ i,__imag__ i,(double)__real__ f,(double)__imag__ f);
 printf("%Lg %Lg %lld %lld %g %Lg\n",__real__ l,__imag__ l,__real__ q,__imag__ q,__imag__ inf(), __imag__ l + l);
 printf("%zu %zu %zu %zu %zu\n",sizeof(__real__ f),sizeof(__imag__ i),sizeof(__real__ ch),sizeof(__imag__ f),sizeof(__typeof__(__real__ (__typeof__(+f))0)));
 __real__ d = 4; __real__ d += 1; double *p = &__real__ d; int n=0; (void)__imag__ (n++, d); printf("%g %g %g %d\n",d,__real__(d+1),*p,n); return 0; }
