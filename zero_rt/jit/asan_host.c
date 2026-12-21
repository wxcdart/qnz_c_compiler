/* Host-side AddressSanitizer (ASan) runtime for zerocc driver --run JIT (Sprint 256).
 *
 * Provides host-compiled definitions of shadow memory and report functions
 * resolved via dlsym(RTLD_DEFAULT) during JIT execution.
 */
#include <stdint.h>
#include <stddef.h>
#include <unistd.h>
#include <sys/mman.h>
#include "../core/san_fmt.h"
#include "../core/asan.h"

uintptr_t __asan_shadow_offset = 0;
int __asan_is_initialized = 0;

#ifdef ZC_BUNDLED_ASAN_HEAP
/* Interposed malloc can be called before main. Publish the offset once,
 * even if two threads reach the runtime for the first time together. */
static unsigned char asan_init_lock;
#define ASAN_READY() __atomic_load_n(&__asan_is_initialized, __ATOMIC_ACQUIRE)
#else
#define ASAN_READY() (__asan_is_initialized)
#endif

void __asan_init(void) {
    if (ASAN_READY()) return;
#ifdef ZC_BUNDLED_ASAN_HEAP
    while (__atomic_test_and_set(&asan_init_lock, __ATOMIC_ACQUIRE)) {
        if (ASAN_READY()) return;
    }
    if (ASAN_READY()) {
        __atomic_clear(&asan_init_lock, __ATOMIC_RELEASE);
        return;
    }
#endif

#if defined(__LP64__) || defined(_LP64) || defined(__x86_64__) || defined(__aarch64__) || (defined(__riscv_xlen) && (__riscv_xlen == 64))
    size_t shadow_sz = (size_t)16 * 1024 * 1024 * 1024 * 1024ULL; /* 16 TB virtual address space */
#else
    size_t shadow_sz = (size_t)512 * 1024 * 1024ULL; /* 512 MB for 32-bit address space */
#endif
    #ifndef MAP_NORESERVE
    #define MAP_NORESERVE 0x4000
    #endif
    void *shadow_mem = mmap(NULL, shadow_sz, PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (shadow_mem == MAP_FAILED || shadow_mem == NULL) {
        shadow_sz = (size_t)2 * 1024 * 1024 * 1024 * 1024ULL; /* 2 TB fallback */
        shadow_mem = mmap(NULL, shadow_sz, PROT_READ | PROT_WRITE,
                          MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    }
    if (shadow_mem == MAP_FAILED || shadow_mem == NULL) {
        shadow_sz = 512 * 1024 * 1024;
        shadow_mem = mmap(NULL, shadow_sz, PROT_READ | PROT_WRITE,
                          MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    }

    if (shadow_mem != MAP_FAILED && shadow_mem != NULL) {
        __asan_shadow_offset = (uintptr_t)shadow_mem;
    }
#ifdef ZC_BUNDLED_ASAN_HEAP
    __atomic_store_n(&__asan_is_initialized, 1, __ATOMIC_RELEASE);
    __atomic_clear(&asan_init_lock, __ATOMIC_RELEASE);
#else
    __asan_is_initialized = 1;
#endif
}

void __asan_poison_memory_region(void const volatile *addr, size_t size, uint8_t val) {
    if (!ASAN_READY()) __asan_init();
    uintptr_t a = (uintptr_t)addr;
    uintptr_t end = a + size;
    for (uintptr_t p = (a & ~7ULL); p < end; p += 8) {
        uint8_t *s = (uint8_t *)((p >> ASAN_SHADOW_SCALE) + __asan_shadow_offset);
        if (p >= a && p + 8 <= end) {
            *s = val;
        } else if (p < a) {
            size_t valid = a - p;
            if (*s == 0 || *s > (uint8_t)valid) {
                *s = (uint8_t)valid;
            }
        } else {
            size_t valid = end - p;
            *s = (uint8_t)valid;
        }
    }
}

void __asan_unpoison_memory_region(void const volatile *addr, size_t size) {
    if (!ASAN_READY()) return;
    uintptr_t a = (uintptr_t)addr;
    uintptr_t end = a + size;
    for (uintptr_t p = (a & ~7ULL); p < end; p += 8) {
        uint8_t *s = (uint8_t *)((p >> ASAN_SHADOW_SCALE) + __asan_shadow_offset);
        *s = ASAN_VALID;
    }
}

void __asan_poison_stack_var(void const volatile *addr, size_t size, size_t rz) {
    if (!ASAN_READY()) __asan_init();
    uintptr_t a = (uintptr_t)addr;
    /* Poison left redzone */
    uintptr_t left_start = a - rz;
    for (uintptr_t p = (left_start & ~7ULL); p < a; p += 8) {
        uint8_t *s = (uint8_t *)((p >> ASAN_SHADOW_SCALE) + __asan_shadow_offset);
        *s = ASAN_STACK_LEFT_RZ;
    }
    /* Unpoison valid variable payload */
    uintptr_t end = a + size;
    for (uintptr_t p = a; p < end; p += 8) {
        uint8_t *s = (uint8_t *)((p >> ASAN_SHADOW_SCALE) + __asan_shadow_offset);
        if (p + 8 <= end) {
            *s = ASAN_VALID;
        } else {
            *s = (uint8_t)(end - p);
        }
    }
    /* Poison right redzone */
    uintptr_t rz_end = end + rz;
    for (uintptr_t p = ((end + 7) & ~7ULL); p < rz_end; p += 8) {
        uint8_t *s = (uint8_t *)((p >> ASAN_SHADOW_SCALE) + __asan_shadow_offset);
        *s = ASAN_STACK_RIGHT_RZ;
    }
}

void __asan_unpoison_stack_frame(void const volatile *frame_bottom, size_t frame_size) {
    if (!ASAN_READY()) return;
    uintptr_t start = (uintptr_t)frame_bottom & ~7ULL;
    uintptr_t end = (uintptr_t)frame_bottom + frame_size;
    for (uintptr_t p = start; p < end; p += 8) {
        uint8_t *s = (uint8_t *)((p >> ASAN_SHADOW_SCALE) + __asan_shadow_offset);
        *s = ASAN_VALID;
    }
}

void __asan_poison_global_var(void const volatile *addr, size_t size, size_t rz) {
    if (!ASAN_READY()) __asan_init();
    uintptr_t a = (uintptr_t)addr;
    /* Unpoison valid payload [a, a + size) */
    uintptr_t end = a + size;
    for (uintptr_t p = (a & ~7ULL); p < end; p += 8) {
        uint8_t *s = (uint8_t *)((p >> ASAN_SHADOW_SCALE) + __asan_shadow_offset);
        if (p + 8 <= end) {
            *s = ASAN_VALID;
        } else {
            *s = (uint8_t)(end - p);
        }
    }
    /* Poison right redzone [end, end + rz) with ASAN_GLOBAL_RZ */
    uintptr_t rz_end = end + rz;
    for (uintptr_t p = ((end + 7) & ~7ULL); p < rz_end; p += 8) {
        uint8_t *s = (uint8_t *)((p >> ASAN_SHADOW_SCALE) + __asan_shadow_offset);
        *s = ASAN_GLOBAL_RZ;
    }
}

void __asan_register_globals(struct __asan_global const *globals, size_t n) {
    if (!globals || n == 0) return;
    for (size_t i = 0; i < n; i++) {
        if (!globals[i].beg) continue;
        size_t rz = globals[i].size_with_redzone > globals[i].size ?
                    (globals[i].size_with_redzone - globals[i].size) : 32;
        __asan_poison_global_var((void *)globals[i].beg, globals[i].size, rz);
    }
}

void __asan_unregister_globals(struct __asan_global const *globals, size_t n) {
    if (!globals || n == 0 || !ASAN_READY()) return;
    for (size_t i = 0; i < n; i++) {
        if (!globals[i].beg) continue;
        size_t total = globals[i].size_with_redzone > globals[i].size ?
                       globals[i].size_with_redzone : (globals[i].size + 32);
        __asan_unpoison_memory_region((void *)globals[i].beg, total);
    }
}

void __asan_report_error(void *addr, size_t size, int is_write, int poison_val) {
    const char *desc = "buffer-overflow";
    if (poison_val == (int)(uint8_t)ASAN_STACK_LEFT_RZ) desc = "stack-buffer-underflow";
    else if (poison_val == (int)(uint8_t)ASAN_STACK_MID_RZ) desc = "stack-buffer-overflow";
    else if (poison_val == (int)(uint8_t)ASAN_STACK_RIGHT_RZ) desc = "stack-buffer-overflow";
    else if (poison_val == (int)(uint8_t)ASAN_STACK_USE_AFTER_SCOPE) desc = "stack-use-after-scope";
    else if (poison_val == (int)(uint8_t)ASAN_HEAP_USE_AFTER_FREE) desc = "heap-use-after-free";
    else if (poison_val == (int)(uint8_t)ASAN_GLOBAL_RZ) desc = "global-buffer-overflow";
#ifdef ZC_BUNDLED_ASAN_HEAP
    else if (poison_val == ASAN_HEAP_RZ) desc = "heap-buffer-overflow";
    else if (poison_val > 0 && poison_val < 8) {
        const uint8_t *shadow = (const uint8_t *)(((uintptr_t)addr >> ASAN_SHADOW_SCALE) + __asan_shadow_offset);
        desc = shadow[1] == ASAN_HEAP_RZ ? "heap-buffer-overflow" : "stack-buffer-overflow";
    }
#else
    else if (poison_val > 0 && poison_val < 8) desc = "stack-buffer-overflow";
#endif

    char buf[512];
    char *p = buf;
    p = san_fmt_str(p, "=================================================================\n");
    p = san_fmt_str(p, "==ERROR: AddressSanitizer: ");
    p = san_fmt_str(p, desc);
    p = san_fmt_str(p, " on address 0x");
    p = san_fmt_hex(p, (uintptr_t)addr);
    p = san_fmt_str(p, "\n");
    p = san_fmt_str(p, is_write ? "WRITE of size " : "READ of size ");
    p = san_fmt_uint(p, (unsigned)size);
    p = san_fmt_str(p, " at 0x");
    p = san_fmt_hex(p, (uintptr_t)addr);
    p = san_fmt_str(p, " thread T0\n");
    p = san_fmt_str(p, "=================================================================\n");

    write(2, buf, p - buf);
    _exit(1);
}

void __asan_check_memory_access(void const volatile *addr, size_t size, int is_write) {
    if (!ASAN_READY()) __asan_init();
    uintptr_t a = (uintptr_t)addr;
    uint8_t *s = (uint8_t *)((a >> ASAN_SHADOW_SCALE) + __asan_shadow_offset);
    uint8_t k = *s;
    if (k != 0) {
        int8_t sk = (int8_t)k;
        if (sk < 0 || ((a & 7) + size > (size_t)k)) {
            __asan_report_error((void *)a, size, is_write, (int)k);
        }
    }
}

#ifdef ZC_BUNDLED_ASAN_HEAP
/* Bundled native code checks every shadow granule intersecting the access,
 * including a heap redzone beyond a fully addressable first granule. */
void __zc_asan_check_range(void const volatile *addr, size_t size, int is_write) {
    if (!ASAN_READY()) __asan_init();
    uintptr_t at = (uintptr_t)addr;
    size_t left = size;
    if (!__asan_shadow_offset || (left && left - 1 > UINTPTR_MAX - at)) {
        __asan_report_error((void *)addr, size, is_write, 0);
        return;
    }
    while (left) {
        unsigned offset = at & 7;
        size_t step = 8 - offset;
        if (step > left) step = left;
        unsigned char poison = *(const unsigned char *)((at >> ASAN_SHADOW_SCALE) + __asan_shadow_offset);
        if (poison && (poison > 7 || offset + step > poison)) {
            __asan_report_error((void *)at, size, is_write, poison);
            return;
        }
        left -= step;
        at += step;
    }
}
#endif
