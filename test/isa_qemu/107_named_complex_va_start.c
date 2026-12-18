/* Sprint 729: va_start accounting for named _Complex parameters.
 * The named-parameter stream walk counted one GP slot for every
 * complex type, so on 64-bit targets the first variadic read after a
 * named _Complex double/long double returned the named value's second
 * half, and after _Complex long long it skipped a GP slot. Shapes:
 * named cf/cd/cld/cll/ci before variadic tails, mixed named streams,
 * and named cd past the FP register window. */
#include <stdio.h>
#include <stdarg.h>

__attribute__((noinline)) double f_cd(_Complex double z, int n, ...) {
    va_list ap; va_start(ap, n);
    _Complex double w = va_arg(ap, _Complex double);
    int t = va_arg(ap, int);
    va_end(ap);
    return __real__ z + __imag__ z + n + __real__ w + __imag__ w + t;
}
__attribute__((noinline)) double f_cd_only(_Complex double z, ...) {
    va_list ap; va_start(ap, z);
    int t = va_arg(ap, int);
    double d = va_arg(ap, double);
    va_end(ap);
    return __real__ z + __imag__ z + t + d;
}
#if __SIZEOF_POINTER__ == 8
__attribute__((noinline)) double f_cf(_Complex float z, ...) {
    va_list ap; va_start(ap, z);
    int t = va_arg(ap, int);
    double d = va_arg(ap, double);
    va_end(ap);
    return __real__ z + __imag__ z + t + d;
}
#endif
__attribute__((noinline)) double f_cl(_Complex long double z, ...) {
    va_list ap; va_start(ap, z);
    _Complex double w = va_arg(ap, _Complex double);
    long long t = va_arg(ap, long long);
    va_end(ap);
    return (double)(__real__ z + __imag__ z) + __real__ w + __imag__ w + t;
}
#if __SIZEOF_POINTER__ == 8
__attribute__((noinline)) double f_mix(double d0, _Complex float cf,
                                      _Complex long double cl, ...) {
    va_list ap; va_start(ap, cl);
    _Complex double w = va_arg(ap, _Complex double);
    int t = va_arg(ap, int);
    va_end(ap);
    return d0 + __real__ cf + __imag__ cf
         + (double)(__real__ cl + __imag__ cl)
         + __real__ w + __imag__ w + t;
}
#endif
#if __SIZEOF_POINTER__ == 8
__attribute__((noinline)) double f_cll(_Complex long long z, int n, ...) {
    va_list ap; va_start(ap, n);
    int t = va_arg(ap, int);
    double d = va_arg(ap, double);
    _Complex double w = va_arg(ap, _Complex double);
    va_end(ap);
    return (double)(__real__ z + __imag__ z) + n + t + d
         + __real__ w + __imag__ w;
}
#endif
__attribute__((noinline)) double f_ci(_Complex int z, ...) {
    va_list ap; va_start(ap, z);
    int t = va_arg(ap, int);
    double d = va_arg(ap, double);
    va_end(ap);
    return __real__ z + __imag__ z + t + d;
}
__attribute__((noinline)) double f_late(double a,double b,double c,double d,
                                        double e,double f,double g,
                                        _Complex double z, ...) {
    va_list ap; va_start(ap, z);
    double t = va_arg(ap, double);
    int i = va_arg(ap, int);
    va_end(ap);
    return a+b+c+d+e+f+g + __real__ z + __imag__ z + t + i;
}
int main(void) {
    _Complex double z = 1.5 + 2.5i, w = 10.5 + 20.25i;
    _Complex float cf = 3.5f + 4.5fi;
    _Complex long double cl = 100.25L + 200.5iL;
    _Complex int ci = 7 + 8i;
    printf("%g\n", f_cd(z, 3, w, 5));
    printf("%g\n", f_cd_only(z, 7, 8.5));
#if __SIZEOF_POINTER__ == 8
    printf("%g\n", f_cf(cf, 7, 8.5));
#endif
    printf("%g\n", f_cl(cl, w, 250LL));
#if __SIZEOF_POINTER__ == 8
    printf("%g\n", f_mix(0.5, cf, cl, w, 9));
#endif
#if __SIZEOF_POINTER__ == 8
    _Complex long long cll = 1000 + 2000i;
    printf("%g\n", f_cll(cll, 3, 7, 8.5, w));
#endif
    printf("%g\n", f_ci(ci, 7, 8.5));
#if __SIZEOF_POINTER__ == 8 || defined(__arm__)
    printf("%g\n", f_late(1,2,4,8,16,32,64, z, 128.5, 9));
#endif
    return 0;
}
