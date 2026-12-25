/* Sprint 1237: Linux fcntl.h owns these declarations across musl profiles. */
#if defined(ZEROCC_UNISTD_ONLY_FCNTL)
#include <unistd.h>
__typeof__(&fcntl) must_not_be_declared;
#elif defined(ZEROCC_UNISTD_ONLY_FALLOCATE)
#include <unistd.h>
__typeof__(&posix_fallocate) must_not_be_declared;
#else
#if defined(ZEROCC_UNISTD_FIRST)
#include <unistd.h>
#endif
#include <fcntl.h>
#if defined(ZEROCC_UNISTD_SECOND)
#include <unistd.h>
#endif

#ifdef __linux__
#define ZC_FCNTL_DECL(ret, name, params) \
    _Static_assert(_Generic(&name, ret (*) params: 1, default: 0), "fcntl.h: " #name);
#include "../../src/zero_cc/core/virtual_headers_fcntl_declarations.def"
#undef ZC_FCNTL_DECL
_Static_assert(sizeof(off_t) == 8, "Linux off_t width");
_Static_assert(_Generic((mode_t)0, unsigned int: 1, default: 0), "Linux mode_t type");
#endif

#ifdef ZEROCC_CONFIGURED_FCNTL_RUNTIME
#include <unistd.h>

int main(void) {
    int fd = creat("file-control-target", (mode_t)0600);
    if (fd < 0) return 10;
    struct flock lock = {.l_type = F_WRLCK, .l_whence = SEEK_SET, .l_start = 0, .l_len = 1};
    if (fcntl(fd, F_GETLK, &lock) || lock.l_type != F_UNLCK) return 11;
    const off_t start = ((off_t)1 << 32) + 4096;
    if (posix_fallocate(fd, start, 4096)) return 12;
    if (lseek(fd, 0, SEEK_END) != start + 4096) return 13;
    if (close(fd) || unlink("file-control-target")) return 14;
    return 0;
}
#else
int main(void) { return 0; }
#endif
#endif
