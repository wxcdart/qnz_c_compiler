#include <stddef.h>
#include <stdio.h>
#include <stdatomic.h>
#ifdef CONTENTION
#include <pthread.h>
#endif

#if WIDE_VECTOR
    typedef unsigned Obj __attribute__((vector_size(WIDE_BYTES)));
#else
    typedef struct { unsigned word[WIDE_BYTES / 4]; } Obj;
#endif

#ifdef WIDE_C11
static _Atomic(Obj) current;
#define LOAD(P, OUT, M) ((*(OUT)) = atomic_load_explicit((P), (M)))
#define STORE(P, IN, M) atomic_store_explicit((P), *(IN), (M))
#define EXCHANGE(P, IN, OUT, M) ((*(OUT)) = atomic_exchange_explicit((P), *(IN), (M)))
#define CAS(P, E, D, W, S, F) atomic_compare_exchange_strong_explicit((P), (E), *(D), (S), (F))
#else
static _Alignas(WIDE_BYTES) Obj current;
#define LOAD(P, OUT, M) __atomic_load((P), (OUT), (M))
#define STORE(P, IN, M) __atomic_store((P), (IN), (M))
#define EXCHANGE(P, IN, OUT, M) __atomic_exchange((P), (IN), (OUT), (M))
#define CAS(P, E, D, W, S, F) __atomic_compare_exchange((P), (E), (D), (W), (S), (F))
#endif

static void fill(Obj *obj, unsigned base) {
    unsigned char *bytes = (unsigned char *)obj;
    for (unsigned i = 0; i < WIDE_BYTES; ++i) bytes[i] = (unsigned char)(base + i);
}

static int equal(const Obj *a, const Obj *b) {
    const unsigned char *x = (const unsigned char *)a;
    const unsigned char *y = (const unsigned char *)b;
    for (unsigned i = 0; i < WIDE_BYTES; ++i) {
        if (x[i] != y[i]) return 0;
    }
    return 1;
}

static int calls;
static int order(void) { ++calls; return __ATOMIC_SEQ_CST; }
static int fail_order(void) { ++calls; return __ATOMIC_ACQUIRE; }
#ifndef WIDE_C11
static int weak_flag(void) { ++calls; return 1; }
#endif

#if defined(WIDE_C11) && !WIDE_VECTOR
static __attribute__((noinline)) Obj read_current(void) {
    return atomic_load(&current);
}

static __attribute__((noinline)) unsigned last_word(Obj value) {
    return value.word[WIDE_BYTES / 4 - 1];
}
#endif

static int serial(void) {
    Obj initial, desired, snapshot, expected;
    fill(&initial, 11);
    fill(&desired, 101);
    fill(&snapshot, 191);
    STORE(&current, &initial, order());
    LOAD(&current, &snapshot, order());
    if (calls != 2 || !equal(&snapshot, &initial)) return 1;
    EXCHANGE(&current, &desired, &snapshot, order());
    if (calls != 3 || !equal(&snapshot, &initial)) return 2;
    LOAD(&current, &snapshot, __ATOMIC_ACQUIRE);
    if (!equal(&snapshot, &desired)) return 3;
    fill(&expected, 101);
    ((unsigned char *)&expected)[WIDE_BYTES - 1] ^= 1;
    if (CAS(&current, &expected, &initial, weak_flag(), order(), fail_order())) return 4;
#ifdef WIDE_C11
    if (calls != 5) return 5;
#else
    if (calls != 6) return 5;
#endif
    if (!equal(&expected, &desired)) return 6;
    LOAD(&current, &snapshot, __ATOMIC_RELAXED);
    if (!equal(&snapshot, &desired)) return 7;
    if (!CAS(&current, &expected, &initial, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) return 8;
    if (!equal(&expected, &desired)) return 9;
    LOAD(&current, &snapshot, __ATOMIC_SEQ_CST);
    if (!equal(&snapshot, &initial)) return 10;
    if (__atomic_is_lock_free(sizeof current, &current)) return 11;
#ifdef WIDE_C11
    if (atomic_is_lock_free(&current)) return 15;
    atomic_store(&current, desired);
    snapshot = atomic_exchange(&current, initial);
    if (!equal(&snapshot, &desired)) return 16;
    expected = initial;
    if (!atomic_compare_exchange_weak_explicit(&current, &expected, desired,
                                               memory_order_acq_rel, memory_order_acquire)) {
        /* Weak may fail spuriously, but its writeback must be exact. */
        if (!equal(&expected, &initial) ||
            !atomic_compare_exchange_strong(&current, &expected, desired)) return 17;
    }
#if !WIDE_VECTOR
    Obj initialized = atomic_load(&current);
    unsigned tail = desired.word[WIDE_BYTES / 4 - 1];
    if (!equal(&initialized, &desired) ||
        atomic_load(&current).word[WIDE_BYTES / 4 - 1] != tail ||
        last_word(atomic_load(&current)) != tail ||
        last_word(read_current()) != tail) return 18;
#endif
#endif
    return 0;
}

#ifdef CONTENTION
static void counter_fill(Obj *obj, unsigned n) {
    unsigned char *bytes = (unsigned char *)obj;
    for (unsigned i = 0; i < WIDE_BYTES; ++i)
        bytes[i] = (unsigned char)((n >> ((i % 4) * 8)) ^ (17 * i));
}

static unsigned counter_read(const Obj *obj) {
    const unsigned char *b = (const unsigned char *)obj;
    return (unsigned)(b[0] ^ 0) | ((unsigned)(b[1] ^ 17) << 8) |
           ((unsigned)(b[2] ^ 34) << 16) | ((unsigned)(b[3] ^ 51) << 24);
}

static void *worker(void *error) {
    Obj expected, next, check;
    for (int i = 0; i < 2000; ++i) {
        LOAD(&current, &expected, __ATOMIC_ACQUIRE);
        do {
            unsigned n = counter_read(&expected);
            counter_fill(&check, n);
            if (!equal(&check, &expected)) { *(int *)error = 1; return 0; }
            counter_fill(&next, n + 1);
        } while (!CAS(&current, &expected, &next, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    }
    return 0;
}

static int threaded(void) {
    pthread_t ids[4];
    int errors[4] = {0, 0, 0, 0};
    Obj start, got, want;
    counter_fill(&start, 0);
    STORE(&current, &start, __ATOMIC_RELEASE);
    for (int i = 0; i < 4; ++i) {
        if (pthread_create(&ids[i], 0, worker, &errors[i])) return 12;
    }
    for (int i = 0; i < 4; ++i) {
        if (pthread_join(ids[i], 0) || errors[i]) return 13;
    }
    LOAD(&current, &got, __ATOMIC_ACQUIRE);
    counter_fill(&want, 8000);
    return equal(&got, &want) ? 0 : 14;
}
#endif

int main(void) {
    int rc = serial();
    if (rc != 0) return rc;
#ifdef CONTENTION
    rc = threaded();
    if (rc != 0) return rc;
#endif
    puts("wide atomics: ok");
    return 0;
}
