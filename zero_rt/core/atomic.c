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
