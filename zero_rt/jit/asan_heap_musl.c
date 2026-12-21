/* Heap redzones for the bundled x86-64 musl ASan runtime (Sprint 913).
 * The public API is interposed only in instrumented native bundled links.
 * Keep the underlying allocator and its internal allocations in musl. */
#include <errno.h>
#include <malloc.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../core/asan.h"

/* Private entry points from the pinned musl archive. The usable-size alias
 * is prepared from musl's own object by the sysroot producer. */
extern void *__libc_malloc(size_t);
extern void *__libc_realloc(void *, size_t);
extern void __libc_free(void *);
extern size_t __zc_asan_real_usable_size(void *);

#define HEAP_RZ ((size_t)32)
#define HEAP_BUCKETS 256
#define HEAP_QUARANTINE_BLOCKS 64
#define HEAP_QUARANTINE_BYTES ((size_t)1024 * 1024)

struct heap_block {
    struct heap_block *next;
    unsigned char *user;
    size_t requested;
    size_t rounded;
    size_t charge;
};

static struct heap_block *buckets[HEAP_BUCKETS];
static struct heap_block *quarantine_head, *quarantine_tail;
static size_t quarantine_bytes, quarantine_blocks;
static unsigned char heap_lock;

static void lock_heap(void) {
    while (__atomic_test_and_set(&heap_lock, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(&heap_lock, __ATOMIC_RELAXED)) { }
    }
}

static void unlock_heap(void) {
    __atomic_clear(&heap_lock, __ATOMIC_RELEASE);
}

static struct heap_block **find_block(const void *p) {
    uintptr_t h = (uintptr_t)p;
    size_t slot = ((h >> 4) ^ (h >> 13)) & (HEAP_BUCKETS - 1);
    struct heap_block **link = &buckets[slot];
    while (*link && (*link)->user != p) link = &(*link)->next;
    return link;
}

static unsigned char *block_shadow(const struct heap_block *b) {
    uintptr_t start = (uintptr_t)b->user - HEAP_RZ;
    return (unsigned char *)((start >> ASAN_SHADOW_SCALE) + __asan_shadow_offset);
}

static void fill_block_shadow(const struct heap_block *b, unsigned char value) {
    memset(block_shadow(b), value, (b->rounded + 2 * HEAP_RZ) >> ASAN_SHADOW_SCALE);
}

static void mark_live(const struct heap_block *b) {
    unsigned char *shadow = block_shadow(b);
    memset(shadow, ASAN_HEAP_RZ, HEAP_RZ >> ASAN_SHADOW_SCALE);
    shadow += HEAP_RZ >> ASAN_SHADOW_SCALE;
    size_t full = b->requested >> ASAN_SHADOW_SCALE;
    memset(shadow, ASAN_VALID, full);
    if (b->requested & 7) shadow[full] = (unsigned char)(b->requested & 7);
    memset(shadow + (b->rounded >> ASAN_SHADOW_SCALE), ASAN_HEAP_RZ, HEAP_RZ >> ASAN_SHADOW_SCALE);
}

/* The heap lock protects the FIFO and its counts. Clear shadow before musl
 * can reuse the allocation, including for uninstrumented libc allocations.
 * The pinned musl private free does not call back into this wrapper. */
static void trim_quarantine(size_t blocks, size_t bytes) {
    while (quarantine_blocks > blocks || quarantine_bytes > bytes) {
        struct heap_block *b = quarantine_head;
        quarantine_head = b->next;
        if (!quarantine_head) quarantine_tail = NULL;
        quarantine_blocks--;
        quarantine_bytes -= b->charge;
        fill_block_shadow(b, ASAN_VALID);
        __libc_free(b);
    }
}

static struct heap_block *allocate_storage(size_t charge) {
    struct heap_block *b = __libc_malloc(charge);
    if (b) return b;
    lock_heap();
    int retry = quarantine_head != NULL;
    trim_quarantine(0, 0);
    unlock_heap();
    return retry ? __libc_malloc(charge) : NULL;
}

static void *allocate(size_t size, size_t align) {
    const size_t extra = sizeof(struct heap_block) + 2 * HEAP_RZ;
    if (align < _Alignof(max_align_t)) align = _Alignof(max_align_t);
    if (size > SIZE_MAX - 7 || align - 1 > SIZE_MAX - extra) {
        errno = ENOMEM;
        return NULL;
    }
    size_t rounded = (size + 7) & ~(size_t)7;
    if (rounded > SIZE_MAX - (align - 1 + extra)) {
        errno = ENOMEM;
        return NULL;
    }
    size_t charge = rounded + align - 1 + extra;
    struct heap_block *b = allocate_storage(charge);
    if (!b) return NULL;
    uintptr_t start = (uintptr_t)b + sizeof *b + HEAP_RZ;
    b->user = (unsigned char *)((start + align - 1) & ~(uintptr_t)(align - 1));
    b->requested = size;
    b->rounded = rounded;
    b->charge = charge;
    __asan_init();
    if (!__asan_shadow_offset) {
        __libc_free(b);
        errno = ENOMEM;
        return NULL;
    }
    mark_live(b);
    lock_heap();
    struct heap_block **link = find_block(b->user);
    b->next = *link;
    *link = b;
    unlock_heap();
    return b->user;
}

void *malloc(size_t size) {
    return allocate(size, _Alignof(max_align_t));
}

void *calloc(size_t count, size_t size) {
    if (size && count > SIZE_MAX / size) {
        errno = ENOMEM;
        return NULL;
    }
    size_t bytes = count * size;
    void *p = malloc(bytes);
    if (p) memset(p, 0, bytes);
    return p;
}

void *aligned_alloc(size_t align, size_t size) {
    if (!align || (align & (align - 1))) {
        errno = EINVAL;
        return NULL;
    }
    return allocate(size, align);
}

void free(void *p) {
    if (!p) return;
    lock_heap();
    struct heap_block **link = find_block(p);
    struct heap_block *b = *link;
    if (!b) {
        unlock_heap();
        __libc_free(p);
        return;
    }
    *link = b->next;
    if (b->charge > HEAP_QUARANTINE_BYTES) {
        fill_block_shadow(b, ASAN_VALID);
        unlock_heap();
        __libc_free(b);
        return;
    }
    trim_quarantine(HEAP_QUARANTINE_BLOCKS - 1, HEAP_QUARANTINE_BYTES - b->charge);
    fill_block_shadow(b, ASAN_HEAP_USE_AFTER_FREE);
    b->next = NULL;
    if (quarantine_tail) quarantine_tail->next = b;
    else quarantine_head = b;
    quarantine_tail = b;
    quarantine_blocks++;
    quarantine_bytes += b->charge;
    unlock_heap();
}

void *realloc(void *p, size_t size) {
    if (!p) return malloc(size);
    lock_heap();
    struct heap_block *b = *find_block(p);
    size_t old_size = b ? b->requested : 0;
    unlock_heap();
    if (!b) return __libc_realloc(p, size);
    void *new = malloc(size);
    if (!new) return NULL;
    memcpy(new, p, old_size < size ? old_size : size);
    free(p);
    return new;
}

size_t malloc_usable_size(void *p) {
    if (!p) return 0;
    lock_heap();
    struct heap_block *b = *find_block(p);
    size_t size = b ? b->requested : 0;
    unlock_heap();
    return b ? size : __zc_asan_real_usable_size(p);
}
