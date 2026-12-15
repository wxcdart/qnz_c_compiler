/* Sprint 574/579: _Atomic _Complex double compound (128-bit CAS on
 * x86-64/AArch64, lock pool on RISC-V64) and _Atomic _Complex long
 * double compound (lock pool) value shapes, both twins. Contention
 * totals live in test/jit/atomic_complex_compound_rmw.c. */
#include <stdatomic.h>
#include <stdio.h>

/* Reference-build libatomic stubs: the musl cross toolchains ship no
 * libatomic, and gcc lowers 16/32-byte atomic ops to these calls.
 * Single-threaded value fixture, so plain memcpy semantics suffice;
 * weak so a real libatomic wins where present. zerocc never calls
 * them (its compound lowering is CAS/lock inline). */
#include <string.h>
__attribute__((weak)) void __atomic_load(unsigned long n, const void *src,
                                         void *dst, int model) {
    (void)model; memcpy(dst, src, n);
}
__attribute__((weak)) void __atomic_store(unsigned long n, void *dst,
                                          const void *src, int model) {
    (void)model; memcpy(dst, src, n);
}
#if __SIZEOF_POINTER__ == 8
__attribute__((weak)) unsigned __int128 __atomic_load_16(const void *src,
                                                          int model) {
    unsigned __int128 v; (void)model; memcpy(&v, src, 16); return v;
}
__attribute__((weak)) void __atomic_store_16(void *dst,
                                             unsigned __int128 v, int model) {
    (void)model; memcpy(dst, &v, 16);
}
__attribute__((weak)) unsigned __int128 __atomic_exchange_16(
    void *ptr, unsigned __int128 v, int model) {
    unsigned __int128 old; (void)model;
    memcpy(&old, ptr, 16); memcpy(ptr, &v, 16); return old;
}
__attribute__((weak)) _Bool __atomic_compare_exchange_16(
    void *ptr, void *expected, unsigned __int128 desired, _Bool weak,
    int success, int failure) {
    (void)weak; (void)success; (void)failure;
    if (memcmp(ptr, expected, 16) == 0) { memcpy(ptr, &desired, 16); return 1; }
    memcpy(expected, ptr, 16); return 0;
}
#endif
__attribute__((weak)) _Bool __atomic_compare_exchange(
    unsigned long n, void *ptr, void *expected, const void *desired,
    int success, int failure) {
    (void)success; (void)failure;
    if (memcmp(ptr, expected, n) == 0) { memcpy(ptr, desired, n); return 1; }
    memcpy(expected, ptr, n); return 0;
}
__attribute__((weak)) void __atomic_exchange(unsigned long n, void *ptr,
                                              const void *desired,
                                              void *ret, int model) {
    (void)model; memcpy(ret, ptr, n); memcpy(ptr, desired, n);
}
__attribute__((weak)) void __atomic_feraiseexcept(int excepts) {
    (void)excepts;
}

static _Atomic _Complex double gd;
static _Atomic _Complex long double gld;

int main(void) {
    gd += 1.0 + 2.0i;
    gd *= 3.0 + 4.0i;   /* -5+10i */
    gd -= 1.0i;         /* -5+9i */
    gd /= 1.0;          /* -5+9i */
    _Complex double d = gd;
    printf("d %d %d align16 %d\n", (int)__real__ d, (int)__imag__ d,
           (int)(sizeof(void *) < 8 || ((unsigned long)&gd & 15) == 0));
    gld += 1.0L + 2.0iL;
    gld *= 2.0L;        /* 2+4i */
    _Complex long double l = gld;
    printf("ld %d %d\n", (int)__real__ l, (int)__imag__ l);
    _Atomic _Complex double local = 6.0 + 8.0i;
    local /= 3.0 + 4.0i; /* 2+0i */
    _Complex double lv = local;
    printf("local %d %d\n", (int)__real__ lv, (int)__imag__ lv);
    /* Sprint 579: plain load/store and generic atomic forms route
     * through the same CAS128/lock-pool mechanism. */
    gd = 11.0 + 12.0i;
    d = gd;
    printf("plain %d %d\n", (int)__real__ d, (int)__imag__ d);
    atomic_store(&gd, 13.0 + 14.0i);
    d = atomic_load(&gd);
    printf("generic %d %d\n", (int)__real__ d, (int)__imag__ d);
    _Complex double old = atomic_exchange(&gd, 15.0 + 16.0i);
    d = gd;
    printf("xchg %d %d now %d %d\n", (int)__real__ old, (int)__imag__ old,
           (int)__real__ d, (int)__imag__ d);
    gld = 17.0L + 18.0iL;
    atomic_store(&gld, 19.0L + 20.0iL);
    l = atomic_load(&gld);
    printf("ld generic %d %d\n", (int)__real__ l, (int)__imag__ l);
    return 0;
}
