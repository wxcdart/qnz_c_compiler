/* Sprint 1544: __builtin_ libm aliases with no <math.h> in scope: result
 * types, argument conversions and (AArch32) the non-variadic float ABI. */
int printf(const char*,...);
int main(void){volatile double v=2.5,w=3; volatile float f=2.5f;
 printf("%d %d %d %d\n",(int)(__builtin_sin(v)*1000),(int)(__builtin_pow(v,w)*1000),(int)(__builtin_expf(f)*1000),(int)(__builtin_fmaf(f,f,f)*1000));
 printf("%d %d %d %d\n",(int)(__builtin_fma(v,w,v)*1000),(int)__builtin_lround(v),(int)__builtin_ldexp(v,3),(int)(__builtin_log(2)*1000));
 return 0;}
