/* GNU vector types are aligned to their size (up to 64): locals, spills,
 * struct members and globals must all meet it, like gcc. */
#ifndef __ZEROCC__
#pragma GCC target("avx512f")
#endif
#include <stdio.h>
#include <stdint.h>
typedef float v4f __attribute__((vector_size(16)));
typedef float v8f __attribute__((vector_size(32)));
typedef float v16f __attribute__((vector_size(64)));
struct S { char c; v8f y; char d; v16f z; };
static v16f g512;
static v8f g256;
static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s\n", m); fails++; } } while (0)
__attribute__((noinline)) static int local_check(int n) {
    v4f a = {1, 2, 3, 4};
    v8f b = {0};
    v16f c = {0};
    char pad[7];
    pad[0] = (char)n;
    CHECK(((uintptr_t)&a & 15) == 0, "v4f local");
    CHECK(((uintptr_t)&b & 31) == 0, "v8f local");
    CHECK(((uintptr_t)&c & 63) == 0, "v16f local");
    c[3] = a[2] + (float)pad[0];
    return (int)c[3];
}
__attribute__((noinline)) static long stk_args(long a,long b,long c,long d,long e,long g,long h,long i,long j){
    _Alignas(64) char buf[64]; buf[0]=(char)a; return h*100+i*10+j+buf[0]; }
int main(void) {
#ifndef __ZEROCC__
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("avx512f")) { printf("AVX-512 not supported by host CPU (skipped)\n"); return 0; }
#endif
    CHECK(_Alignof(v4f) == 16, "alignof v4f");
    CHECK(_Alignof(v8f) == 32, "alignof v8f");
    CHECK(_Alignof(v16f) == 64, "alignof v16f");
    struct S s;
    CHECK(_Alignof(struct S) == 64, "alignof struct");
    CHECK(((uintptr_t)&s.y & 31) == 0, "member y");
    CHECK(((uintptr_t)&s.z & 63) == 0, "member z");
    CHECK(((uintptr_t)&s & 63) == 0, "struct S");
    CHECK(sizeof(struct S) == 192, "sizeof struct");
    CHECK(((uintptr_t)&g512 & 63) == 0, "global v16f");
    CHECK(((uintptr_t)&g256 & 31) == 0, "global v8f");
    CHECK(local_check(4) == 7, "local value");
    for (int i = 0; i < 3; i++) CHECK(local_check(i) == 3 + i, "local loop");
    CHECK(stk_args(1,2,3,4,5,6,7,8,9) == 790, "stack args with _Alignas local");
    printf(fails ? "valign: %d FAIL\n" : "valign ok\n", fails);
    return fails != 0;
}
