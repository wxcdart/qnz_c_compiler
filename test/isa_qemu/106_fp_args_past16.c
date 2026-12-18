/* Sprint 728: 17+ FP arguments. IRCallMeta and the OP_CALL_FPSLOT
 * producer capped the FP stream at 16 entries, so FP args 17+ read as
 * zero (or garbage) on the x86-64/AArch64 raw path and the MC consumer
 * read past fp_offsets. Powers of two make any dropped arg visible in
 * the sum. Covers fixed, variadic, mixed-int, and nested shapes. */
#include <stdio.h>
#include <stdarg.h>

__attribute__((noinline)) double sum17d(double a0,double a1,double a2,double a3,
    double a4,double a5,double a6,double a7,double a8,double a9,double a10,
    double a11,double a12,double a13,double a14,double a15,double a16) {
    return a0+a1+a2+a3+a4+a5+a6+a7+a8+a9+a10+a11+a12+a13+a14+a15+a16;
}
__attribute__((noinline)) double sum20f(float a0,float a1,float a2,float a3,
    float a4,float a5,float a6,float a7,float a8,float a9,float a10,float a11,
    float a12,float a13,float a14,float a15,float a16,float a17,float a18,
    float a19) {
    return (double)a0+a1+a2+a3+a4+a5+a6+a7+a8+a9+a10+a11+a12+a13+a14+a15
         + a16+a17+a18+a19;
}
__attribute__((noinline)) double mix17(int i0, double a0,double a1,double a2,
    double a3,double a4,double a5,double a6,double a7,double a8,double a9,
    double a10,double a11,double a12,double a13,double a14,double a15,
    double a16, int i1) {
    return i0 + a0+a1+a2+a3+a4+a5+a6+a7+a8+a9+a10+a11+a12+a13+a14+a15+a16 + i1;
}
__attribute__((noinline)) double vsum(int n, ...) {
    va_list ap; va_start(ap, n); double r = 0;
    for (int i = 0; i < n; i++) r += va_arg(ap, double);
    va_end(ap); return r;
}
int main(void) {
    printf("%g\n", sum17d(1,2,4,8,16,32,64,128,256,512,1024,2048,4096,8192,
                          16384,32768,65536));
    printf("%g\n", sum20f(1,2,4,8,16,32,64,128,256,512,1024,2048,4096,8192,
                          16384,32768,65536,131072,262144,524288));
    printf("%g\n", mix17(1000000, 1,2,4,8,16,32,64,128,256,512,1024,2048,
                         4096,8192,16384,32768,65536, 2000000));
    printf("%g\n", vsum(17, 1.0,2.0,4.0,8.0,16.0,32.0,64.0,128.0,256.0,
                        512.0,1024.0,2048.0,4096.0,8192.0,16384.0,32768.0,
                        65536.0));
    printf("%g\n", sum17d(1,2,4,8,16,32,64,128,256,512,1024,2048,4096,8192,
                          16384,32768,
                          sum17d(1,2,4,8,16,32,64,128,256,512,1024,2048,4096,
                                 8192,16384,32768,65536)));
    return 0;
}
