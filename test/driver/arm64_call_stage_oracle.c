#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>

long sink3(long a, long b, long c) { return 100*a + 10*b + c; }
long sink9(long a, long b, long c, long d, long e, long f, long g, long h, long i) {
    return a + 2*b + 3*c + 4*d + 5*e + 6*f + 7*g + 8*h + 9*i;
}
double sink_mix(long a, long b, long c, long d, long e, long f, long g, long h, long i,
                double j, double k, double l, double m, double n, double o, double p, double q, double r) {
    return (double)sink9(a,b,c,d,e,f,g,h,i) + j + 2*k + 3*l + 4*m + 5*n + 6*o + 7*p + 8*q + 9*r;
}
long sink_var(unsigned n, ...) {
    va_list ap;
    va_start(ap,n);
    long got=0;
    for (unsigned i=0;i<n;++i) got+=(long)(i+1)*va_arg(ap,long);
    va_end(ap);
    return got;
}
void copy_words(unsigned long *, const unsigned long *, size_t);
long reg_args(long,long,long), indirect(long (*)(long,long,long),long,long,long), stack_args(long), var_args(long);
double mixed_args(long,double);

int main(void) {
    unsigned long a[4]={11,22,33,44}, b[4]={0,0,0,42};
    copy_words(b,a,3);
    if (b[0]!=11 || b[1]!=22 || b[2]!=33 || b[3]!=42) return 1;
    if (reg_args(1,2,3)!=312 || indirect(sink3,1,2,3)!=231) return 2;
    if (stack_args(3)!=375 || var_args(3)!=375) return 3;
    if (mixed_args(3,0.5)!=637.5) return 4;
    puts("aligned raw calls: memcpy, direct/indirect, spilled integer/mixed FP, variadic");
    return 0;
}
