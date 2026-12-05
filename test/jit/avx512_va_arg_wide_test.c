/* va_arg(ap, __m256 / __m512) on x86-64 System V: unnamed 32/64-byte vectors are
 * passed in memory, aligned to their size, by both the caller and va_arg. Expected
 * output comes from a gcc-compiled build of the same code (gcc caller + zerocc
 * callee and the reverse were also checked at -O0 and -O2). */
#ifndef __ZEROCC__
#pragma GCC target("avx512f")
#endif
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <immintrin.h>

__attribute__((noinline)) __m256 sum256(int n, ...) {
    va_list ap; va_start(ap, n); __m256 s = _mm256_setzero_ps();
    for (int i = 0; i < n; i++) s = _mm256_add_ps(s, va_arg(ap, __m256));
    va_end(ap); return s; }
__attribute__((noinline)) __m512 sum512(int n, ...) {
    va_list ap; va_start(ap, n); __m512 s = _mm512_setzero_ps();
    for (int i = 0; i < n; i++) s = _mm512_add_ps(s, va_arg(ap, __m512));
    va_end(ap); return s; }
__attribute__((noinline)) double mix(int n, ...) {
    va_list ap; va_start(ap, n); double acc = 0;
    for (int i = 0; i < n; i++) { int k = va_arg(ap, int); double d = va_arg(ap, double); __m256 v = va_arg(ap, __m256); __m128 w = va_arg(ap, __m128); __m512 z = va_arg(ap, __m512); long l = va_arg(ap, long);
      float t[16], u[4]; _mm256_storeu_ps(t, v); _mm_storeu_ps(u, w); float zz[16]; _mm512_storeu_ps(zz, z);
      acc += k*d + t[0] + 10*t[7] + u[0] + 100*u[3] + zz[0] + 1000*zz[15] + l; }
    va_end(ap); return acc; }

static char out_buf[1024];
static int out_len;
#define printf(...) (out_len += snprintf(out_buf + out_len, sizeof(out_buf) - (size_t)out_len, __VA_ARGS__))
static const char expected[] =
    "s256 3 10 6\n"
    "s256x10 15 50\n"
    "s512 4 19 11\n"
    "s512x9 19 79\n"
    "mix 19732.5\n";
int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f")) { printf("AVX-512 not supported by host CPU (skipped)\n"); return 0; }
#endif
    float ia[8]={1,2,3,4,5,6,7,8}, id[16]={1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16}, ib[8]={2,2,2,2,2,2,2,2}, ic[16]={3,3,3,3,3,3,3,3,3,3,3,3,3,3,3,3};
    __m256 a = _mm256_loadu_ps(ia), b = _mm256_loadu_ps(ib);
    __m512 c = _mm512_loadu_ps(ic), d = _mm512_loadu_ps(id);
    float t[16];
    _mm256_storeu_ps(t, sum256(2, a, b)); printf("s256 %g %g %g\n", t[0], t[7], t[3]);
    _mm256_storeu_ps(t, sum256(10, a, b, a, b, a, b, a, b, a, b)); printf("s256x10 %g %g\n", t[0], t[7]);
    _mm512_storeu_ps(t, sum512(2, c, d)); printf("s512 %g %g %g\n", t[0], t[15], t[7]);
    _mm512_storeu_ps(t, sum512(9, c, d, c, d, c, d, c, d, c)); printf("s512x9 %g %g\n", t[0], t[15]);
    printf("mix %g\n", mix(2, 1, 1.5, a, _mm_loadu_ps(ib), c, 7L, 2, 2.5, b, _mm_loadu_ps(ia), d, 9L));
#undef printf
    if (strcmp(out_buf, expected) != 0) { fputs("MISMATCH\n", stdout); fputs(out_buf, stdout); return 1; }
    puts("avx512_va_arg_wide: OK");
    return 0; }
