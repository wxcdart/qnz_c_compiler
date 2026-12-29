/* Shared zero_rt lock pool and wide generic atomic helpers. MIT License. */
#include "atomic.h"

/* Sprint 574: hashed spinlock pool for _Atomic _Complex compound
 * assignment where no whole-object hardware CAS exists (_Complex
 * long double everywhere, _Complex double on RISC-V64). Same shape
 * as libatomic's lock pool: the lock is chosen by address hash, so
 * unrelated objects rarely contend and every compound update of one
 * object serializes. This pool uses acquire/release ordering and is not
 * reentrant: do not recurse into an operation hashing to the same lock.
 * The lowering never calls user code while holding a bucket. */
static int __zc_atomic_locks[64];

static int *__zc_atomic_lock_for(const void *p) {
    unsigned long h = (unsigned long)p;
    h = (h >> 4) ^ (h >> 10);
    return &__zc_atomic_locks[h & 63ul];
}

void __zc_atomic_lock_acquire(const void *p) {
    int *lock = __zc_atomic_lock_for(p);
    while (__atomic_exchange_n(lock, 1, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(lock, __ATOMIC_RELAXED)) {
        }
    }
}

void __zc_atomic_lock_release(const void *p) {
    __atomic_store_n(__zc_atomic_lock_for(p), 0, __ATOMIC_RELEASE);
}

#if !defined(__arm__) && !defined(_WIN32)
/* Wide generic atomic operations share the runtime lock pool. Full fences
 * provide sequentially consistent ordering even when differently hashed
 * objects are accessed; weaker requested orders may use this same path.
 * All callers accessing one object must use the same runtime instance. */
static void zc_wide_atomic_begin(const void *obj) {
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __zc_atomic_lock_acquire(obj);
}

static void zc_wide_atomic_end(const void *obj) {
    __zc_atomic_lock_release(obj);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}

void __zc_wide_atomic_load(void *obj, void *out, unsigned size, unsigned unused) {
    (void)unused;
    zc_wide_atomic_begin(obj);
    for (unsigned i = 0; i < size; ++i)
        ((unsigned char *)out)[i] = ((const volatile unsigned char *)obj)[i];
    zc_wide_atomic_end(obj);
}

void __zc_wide_atomic_store(void *obj, const void *value, unsigned size, unsigned unused) {
    (void)unused;
    zc_wide_atomic_begin(obj);
    for (unsigned i = 0; i < size; ++i)
        ((volatile unsigned char *)obj)[i] = ((const unsigned char *)value)[i];
    zc_wide_atomic_end(obj);
}

void __zc_wide_atomic_exchange(void *obj, const void *value, void *out, unsigned size) {
    unsigned char old[64];
    if (size != 32 && size != 64) return;
    zc_wide_atomic_begin(obj);
    for (unsigned i = 0; i < size; ++i) {
        old[i] = ((const volatile unsigned char *)obj)[i];
        ((volatile unsigned char *)obj)[i] = ((const unsigned char *)value)[i];
    }
    zc_wide_atomic_end(obj);
    for (unsigned i = 0; i < size; ++i) ((unsigned char *)out)[i] = old[i];
}

int __zc_wide_atomic_compare_exchange(void *obj, void *expected, const void *desired, unsigned size) {
    zc_wide_atomic_begin(obj);
    int equal = 1;
    for (unsigned i = 0; i < size; ++i) {
        if (((const volatile unsigned char *)obj)[i] != ((unsigned char *)expected)[i]) {
            equal = 0;
            break;
        }
    }
    if (equal) {
        for (unsigned i = 0; i < size; ++i)
            ((volatile unsigned char *)obj)[i] = ((const unsigned char *)desired)[i];
    } else {
        for (unsigned i = 0; i < size; ++i)
            ((unsigned char *)expected)[i] = ((const volatile unsigned char *)obj)[i];
    }
    zc_wide_atomic_end(obj);
    return equal;
}
#endif

#if __SIZEOF_POINTER__ == 4
/* 64-bit atomics for 32-bit targets (Sprint 1402). Everything is a CAS
 * loop, so a torn plain read of *obj only costs a retry. ARM Linux uses
 * the kernel's __kuser_cmpxchg64 (ldrexd/strexd), which is atomic against
 * gcc-built code too; RV32 and bare metal share the lock pool. */
static int zc_a64_cas(volatile unsigned long long *p, unsigned long long old,
                      unsigned long long nw) {
#if defined(__arm__) && defined(__linux__) && __STDC_HOSTED__
    typedef int (*zc_kuser_cas64)(const unsigned long long *, const unsigned long long *,
                                  volatile unsigned long long *);
    return ((zc_kuser_cas64)0xffff0f60u)(&old, &nw, p) == 0;
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __zc_atomic_lock_acquire((const void *)p);
    int equal = *p == old;
    if (equal) *p = nw;
    __zc_atomic_lock_release((const void *)p);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    return equal;
#endif
}

/* op: see ZC_A64_* in zero_cc/ir/lowering/internal.h. */
static unsigned long long zc_a64_apply(unsigned long long a, unsigned long long b, unsigned op) {
    if (op & 32u) {
        union { unsigned long long u; double d; } x, y;
        x.u = a;
        y.u = b;
        switch (op & 15u) {
        case 2: x.d += y.d; break;
        case 3: x.d -= y.d; break;
        case 7: x.d *= y.d; break;
        default: x.d /= y.d; break;
        }
        return x.u;
    }
    switch (op & 15u) {
    case 0: return a;
    case 1: return b;
    case 2: return a + b;
    case 3: return a - b;
    case 4: return a & b;
    case 5: return a | b;
    case 6: return a ^ b;
    case 7: return a * b;
    case 8: return (unsigned long long)((long long)a / (long long)b);
    case 9: return a / b;
    case 10: return (unsigned long long)((long long)a % (long long)b);
    case 11: return a % b;
    case 12: return a << (unsigned)b;
    case 13: return (unsigned long long)((long long)a >> (unsigned)b);
    default: return a >> (unsigned)b;
    }
}

/* Writes the old value to *out, or the new one when op has bit 4 set. */
void __zc_atomic64_rmw(void *obj, const void *value, void *out, unsigned op) {
    volatile unsigned long long *p = obj;
    unsigned long long v = *(const unsigned long long *)value;
    unsigned long long old, nw;
    do {
        old = *p;
        nw = zc_a64_apply(old, v, op);
    } while (!zc_a64_cas(p, old, nw));
    *(unsigned long long *)out = (op & 16u) ? nw : old;
}

int __zc_atomic64_cas(void *obj, void *expected, const void *desired, unsigned unused) {
    volatile unsigned long long *p = obj;
    unsigned long long want = *(unsigned long long *)expected;
    unsigned long long nw = *(const unsigned long long *)desired;
    (void)unused;
    for (;;) {
        unsigned long long old = *p;
        if (old == want) {
            if (zc_a64_cas(p, want, nw)) return 1;
        } else if (zc_a64_cas(p, old, old)) {
            *(unsigned long long *)expected = old;
            return 0;
        }
    }
}
#endif
