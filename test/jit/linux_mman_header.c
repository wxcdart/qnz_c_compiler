#include <stdio.h>
#include <sys/mman.h>
#ifdef __ZEROCC__
#include <linux/mman.h>
#else
/* Host reference build (make test compiles test/jit with musl-gcc,
 * which has no kernel UAPI headers): spell the expected values. */
#ifndef MLOCK_ONFAULT
#define MLOCK_ONFAULT 1
#endif
#ifndef MAP_POPULATE
#define MAP_POPULATE 0x08000
#endif
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif
#ifndef MADV_DONTDUMP
#define MADV_DONTDUMP 16
#endif
#endif

/* Sprint 1043 (OpenSSL crypto/mem_sec.c): <linux/mman.h> is a kernel
 * UAPI header musl does not ship; the virtual header supplies the
 * constants (MLOCK_ONFAULT for mlock2) without redefining the MAP_*
 * subset <sys/mman.h> already provided. */
int main(void) {
    char *page = mmap(0, 4096, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    int ok = page != MAP_FAILED && MLOCK_ONFAULT == 1 &&
             MAP_POPULATE == 0x08000 &&
             MAP_FIXED_NOREPLACE == 0x100000 && MAP_ANONYMOUS == 32 &&
             PROT_READ == 1 && MADV_DONTDUMP == 16 &&
             mlock(page, 4096) == 0 &&
             madvise(page, 4096, MADV_NORMAL) == 0 &&
             munlock(page, 4096) == 0 && munmap(page, 4096) == 0;
    printf("%s\n", ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}
