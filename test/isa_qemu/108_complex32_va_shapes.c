/* Sprint 732: 32-bit _Complex va_arg / parameter shapes.
 * RV32 _Complex long double va_arg fell through to the 64-bit FP
 * stream; named _Complex float read zero on ILP32 (AArch32 variadic
 * core-word stream, RV32 float-bits fa halves plus an fsd param save
 * that overwrote the next slot); a named _Complex double half past
 * the FP window lost its high word in a single 4-byte stack slot. */
#include <stdio.h>
#include <stdarg.h>

__attribute__((noinline)) double v_cld(int n, ...) {
    va_list ap; va_start(ap, n);
    _Complex long double z = va_arg(ap, _Complex long double);
    int t = va_arg(ap, int);
    va_end(ap);
    return (double)(__real__ z + __imag__ z) + t;
}
__attribute__((noinline)) double v_cld_tail(int n, ...) {
    va_list ap; va_start(ap, n);
    _Complex long double z = va_arg(ap, _Complex long double);
    double d = va_arg(ap, double);
    const char *s = va_arg(ap, const char *);
    int t = va_arg(ap, int);
    va_end(ap);
    return (double)(__real__ z + __imag__ z) + d + s[0] + t;
}
__attribute__((noinline)) double named_cf_fixed(_Complex float z, int i) {
    return __real__ z + __imag__ z + i;
}
__attribute__((noinline)) double named_cf_var(_Complex float z, ...) {
    va_list ap; va_start(ap, z);
    int t = va_arg(ap, int);
    double d = va_arg(ap, double);
    va_end(ap);
    return __real__ z + __imag__ z + t + d;
}
__attribute__((noinline)) double named_icf(int i, _Complex float z, ...) {
    va_list ap; va_start(ap, z);
    int t = va_arg(ap, int);
    va_end(ap);
    return i + __real__ z + __imag__ z + t;
}
__attribute__((noinline)) double late_cd(double a,double b,double c,double d,
                                         double e,double f,double g,
                                         _Complex double z, ...) {
    va_list ap; va_start(ap, z);
    double t = va_arg(ap, double);
    int i = va_arg(ap, int);
    va_end(ap);
    return a+b+c+d+e+f+g + __real__ z + __imag__ z + t + i;
}
__attribute__((noinline)) double late_cf(float a,float b,float c,float d,
                                         float e,float f,float g,
                                         _Complex float z, ...) {
    va_list ap; va_start(ap, z);
    int t = va_arg(ap, int);
    double d2 = va_arg(ap, double);
    va_end(ap);
    return a+b+c+d+e+f+g + __real__ z + __imag__ z + t + d2;
}
__attribute__((noinline)) double many_int_cf(int a,int b,int c,int d,
                                             int e,int f,int g,int h,
                                             _Complex float z, ...) {
    va_list ap; va_start(ap, z);
    int t = va_arg(ap, int);
    va_end(ap);
    return a+b+c+d+e+f+g+h + __real__ z + __imag__ z + t;
}
__attribute__((noinline)) double fixed_late_cd(double a,double b,double c,
                                               double d,double e,double f,
                                               double g,double h,
                                               _Complex double z) {
    return a+b+c+d+e+f+g+h + __real__ z + __imag__ z;
}
__attribute__((noinline)) double fixed_late_cf(float a,float b,float c,
                                               float d,float e,float f,
                                               float g,float h,
                                               _Complex float z, int i) {
    return a+b+c+d+e+f+g+h + __real__ z + __imag__ z + i;
}
int main(void) {
    _Complex long double cl = 100.25L + 200.5iL;
    _Complex float cf = 3.5f + 4.5fi;
    _Complex double cd = 1.5 + 2.5i;
    printf("cld %g\n", v_cld(1, cl, 7));
    printf("cld_tail %g\n", v_cld_tail(1, cl, 0.5, "A", 7));
    printf("cff %g\n", named_cf_fixed(cf, 3));
    printf("cfv %g\n", named_cf_var(cf, 7, 8.5));
    printf("icf %g\n", named_icf(3, cf, 7));
    printf("late_cd %g\n", late_cd(1,2,4,8,16,32,64,cd,128.5,9));
    printf("late_cf %g\n", late_cf(1,2,4,8,16,32,64,cf,7,8.5));
    printf("many_int_cf %g\n", many_int_cf(1,2,4,8,16,32,64,128,cf,7));
    printf("fixed_cd %g\n", fixed_late_cd(1,2,4,8,16,32,64,128,cd));
    printf("fixed_cf %g\n", fixed_late_cf(1,2,4,8,16,32,64,128,cf,7));
    return 0;
}
