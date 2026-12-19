/* Sprint 765: by-value __int128 argument/return on AArch32/RISC-V32.
 * gcc has no __int128 on 32-bit targets, so the internal ABI follows
 * the 16-byte aggregate convention: hidden-pointer argument, hidden
 * sret-pointer return. The caller used the 64-bit two-GP-unit model
 * while the callee saved one hidden pointer, desyncing every later
 * argument (two __int128 args segfaulted; a trailing int was lost).
 * isa-skip: aarch32 riscv32 (reference gcc has no __int128 on 32-bit
 * targets; zerocc side verified under QEMU directly, 64-bit ISAs run
 * the differential here). */
#include <stdio.h>
#include <stdarg.h>

__attribute__((noinline)) static __int128 id128(__int128 v) { return v; }
__attribute__((noinline)) static long long hi128(__int128 v) {
    return (long long)(v >> 64);
}
__attribute__((noinline)) static long long use2(__int128 a, __int128 b) {
    return (long long)(a >> 64) + (long long)(b >> 64);
}
__attribute__((noinline)) static long long mix(int a, __int128 v, int z) {
    return a + (long long)(v >> 64) + z;
}
__attribute__((noinline)) static long long tail(int a, int b, int c, int d,
        int e, int f, int g, __int128 v, int z) {
    return a + b + c + d + e + f + g + (long long)(v >> 64) + z;
}
__attribute__((noinline)) static long long fmix(double d, __int128 v, float f) {
    return (long long)d + (long long)(v >> 64) + (long long)f;
}
__attribute__((noinline)) static __int128 fpret(double d) { return d * 2; }
__attribute__((noinline)) static long long vav(int n, ...) {
    va_list ap; va_start(ap, n);
    long long s = 0;
    for (int i = 0; i < n; i++) {
        __int128 v = va_arg(ap, __int128);
        s += (long long)(v >> 64);
    }
    va_end(ap);
    return s;
}
__attribute__((noinline)) static long long vastack(int a, int b, int c, int d,
        int e, ...) {
    va_list ap; va_start(ap, e);
    __int128 v = va_arg(ap, __int128);
    int z = va_arg(ap, int);
    va_end(ap);
    return a + b + c + d + e + (long long)(v >> 64) + z;
}
struct S { __int128 v; int z; };
__attribute__((noinline)) static long long sarg(struct S s) {
    return (long long)(s.v >> 64) + s.z;
}
__attribute__((noinline)) static struct S sret(__int128 v) {
    struct S s; s.v = v; s.z = 3; return s;
}
static __int128 inl(__int128 v) { return v + 1; }
__attribute__((noinline)) static __int128 narrow_ret(int x) { return x; }
__attribute__((noinline)) static int narrow_param(__int128 v) {
    return (int)(v >> 64);
}

int main(void) {
    __int128 v = ((__int128)7 << 70) + 1;
    __int128 w = ((__int128)9 << 70) + 7;
    long long (*fp)(__int128, __int128) = use2;
    __int128 (*ip)(__int128) = id128;
    struct S s; s.v = v; s.z = 4;
    long long nest(__int128 x) { return (long long)(x >> 64); }
    __int128 nestret(__int128 x) { return x + 2; }
    int fails = 0;
    fails += hi128(id128(v)) != 448;
    fails += use2(v, w) != 1024;
    fails += fp(v, w) != 1024;
    fails += hi128(ip(w)) != 576;
    fails += mix(1, v, 2) != 451;
    fails += tail(1, 2, 3, 4, 5, 6, 7, v, 8) != 484;
    fails += fmix(10.5, v, 2.5f) != 460;
    fails += (long long)fpret(21.0) != 42;
    fails += vav(2, v, w) != 1024;
    fails += vastack(1, 2, 3, 4, 5, v, 6) != 469;
    fails += sarg(s) != 452;
    fails += sret(w).z != 3;
    fails += hi128(sret(w).v) != 576;
    fails += hi128(inl(v)) != 448;
    fails += nest(v) != 448;
    fails += hi128(nestret(w)) != 576;
    fails += hi128(id128(v) + id128(w)) != 1024;
    fails += hi128(id128(-1)) != -1;
    fails += hi128(narrow_ret(-3)) != -1;
    fails += narrow_param(v) != 448;
    fails += hi128(-1) != -1;
    printf("fails=%d\n", fails);
    return fails != 0;
}
