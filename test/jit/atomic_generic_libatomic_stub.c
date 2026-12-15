/* Sprint 581: a TU may define the libatomic runtime entry points
 * (__atomic_load/store/exchange/compare_exchange with a leading size
 * argument, as reference-build fixtures do) and still use the
 * stdatomic macros, which expand to the GCC generic builtin forms of
 * the same names without the size argument. The semantic passes must
 * not validate the builtin forms against the libatomic prototypes
 * (579's isa_qemu 70_atomic_complex128.c failed to build on every
 * ISA in CI for exactly this). */
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

__attribute__((weak)) void __atomic_load(unsigned long n, const void *src,
                                         void *dst, int model) {
    (void)model; memcpy(dst, src, n);
}
__attribute__((weak)) void __atomic_store(unsigned long n, void *dst,
                                          const void *src, int model) {
    (void)model; memcpy(dst, src, n);
}
__attribute__((weak)) void __atomic_exchange(unsigned long n, void *ptr,
                                             const void *desired,
                                             void *ret, int model) {
    (void)model; memcpy(ret, ptr, n); memcpy(ptr, desired, n);
}
__attribute__((weak)) _Bool __atomic_compare_exchange(
    unsigned long n, void *ptr, void *expected, const void *desired,
    int success, int failure) {
    (void)success; (void)failure;
    if (memcmp(ptr, expected, n) == 0) { memcpy(ptr, desired, n); return 1; }
    memcpy(expected, ptr, n); return 0;
}

static _Atomic _Complex double gd;

int main(void) {
    atomic_store(&gd, 13.0 + 14.0i);
    _Complex double d = atomic_load(&gd);
    printf("generic %d %d\n", (int)__real__ d, (int)__imag__ d);
    _Complex double old = atomic_exchange(&gd, 15.0 + 16.0i);
    d = gd;
    printf("xchg %d %d now %d %d\n", (int)__real__ old, (int)__imag__ old,
           (int)__real__ d, (int)__imag__ d);
    _Complex double expected = 15.0 + 16.0i;
    int ok = atomic_compare_exchange_strong(&gd, &expected, 17.0 + 18.0i);
    d = gd;
    printf("cas %d %d %d\n", ok, (int)__real__ d, (int)__imag__ d);
    return 0;
}
