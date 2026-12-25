/* Sprint 1238: distinct musl visibility and configured behavior for the two APIs. */
#if defined(ZEROCC_FILE_UNISTD_ONLY)
#include <unistd.h>
#else
#include <fcntl.h>
#endif

#if defined(ZEROCC_FADVISE_MUST_BE_ABSENT)
__typeof__(&posix_fadvise) must_not_be_declared;
#endif
#if defined(ZEROCC_LOCKF_MUST_BE_ABSENT)
__typeof__(&lockf) must_not_be_declared;
#endif
#if defined(ZEROCC_LOCKF_FLAGS_MUST_BE_ABSENT)
#if defined(F_ULOCK) || defined(F_LOCK) || defined(F_TLOCK) || defined(F_TEST)
#error lockf operations must be absent in this profile
#endif
#endif
#if defined(ZEROCC_FADVISE_FLAGS_MUST_BE_ABSENT)
#if defined(POSIX_FADV_NORMAL) || defined(POSIX_FADV_RANDOM) || defined(POSIX_FADV_SEQUENTIAL) || \
    defined(POSIX_FADV_WILLNEED) || defined(POSIX_FADV_DONTNEED) || defined(POSIX_FADV_NOREUSE)
#error advice flags must be absent from unistd.h alone
#endif
#endif

#if defined(__linux__) && !defined(ZEROCC_FILE_UNISTD_ONLY)
#define ZC_FADVISE_DECL(ret, name, params) \
    _Static_assert(_Generic(&name, ret (*) params: 1, default: 0), "advice type: " #name);
#define ZC_FADVISE_FLAG(name, value) _Static_assert(name == value, "advice flag: " #name);
#include "../../src/zero_cc/core/virtual_headers_file_advice.def"
#undef ZC_FADVISE_FLAG
#undef ZC_FADVISE_DECL
#endif

#if defined(ZEROCC_LOCKF_MUST_BE_VISIBLE)
#define ZC_LOCKF_DECL(ret, name, params) \
    _Static_assert(_Generic(&name, ret (*) params: 1, default: 0), "lock type: " #name);
#define ZC_LOCKF_OP(name, value) _Static_assert(name == value, "lock operation: " #name);
#include "../../src/zero_cc/core/virtual_headers_file_lockf.def"
#undef ZC_LOCKF_OP
#undef ZC_LOCKF_DECL
#endif

#if defined(ZEROCC_CONFIGURED_ADVICE_RUNTIME)
#include <errno.h>
#include <unistd.h>

int main(void) {
    int fd = open("advice-target", O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd < 0) return 10;
    const off_t start = ((off_t)1 << 32) + 4096;
    if (ftruncate(fd, start + 4096)) return 11;
    if (posix_fadvise(fd, start, 4096, POSIX_FADV_SEQUENTIAL)) return 12;
    errno = 0;
    if (posix_fadvise(-1, start, 4096, POSIX_FADV_SEQUENTIAL) != EBADF || errno) return 13;
    if (close(fd) || unlink("advice-target")) return 14;
    return 0;
}
#elif defined(ZEROCC_CONFIGURED_LOCKF_CALLS)
int call_lockf_try(int fd, off_t length) { return lockf(fd, F_TLOCK, length); }
int call_lockf_test(int fd, off_t length) { return lockf(fd, F_TEST, length); }
int call_lockf_unlock(int fd, off_t length) { return lockf(fd, F_ULOCK, length); }
#elif defined(ZEROCC_CONFIGURED_LOCKF_RUNTIME)
#include <errno.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

int call_lockf_try(int fd, off_t length);
int call_lockf_test(int fd, off_t length);
int call_lockf_unlock(int fd, off_t length);

int main(void) {
    int fd = open("lockf-target", O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd < 0) return 20;
    const off_t start = ((off_t)1 << 32) + 4096;
    if (lseek(fd, start, SEEK_SET) != start || call_lockf_try(fd, 8)) return 21;
    pid_t child = fork();
    if (child < 0) return 22;
    if (child == 0) {
        if (lseek(fd, start + 16, SEEK_SET) != start + 16 || call_lockf_test(fd, 1)) _exit(23);
        if (lseek(fd, start + 4, SEEK_SET) != start + 4 || call_lockf_test(fd, 1) != -1 || errno != EACCES) _exit(24);
        _exit(0);
    }
    int status = 0;
    if (waitpid(child, &status, 0) != child || !WIFEXITED(status)) return 25;
    if (WEXITSTATUS(status)) return WEXITSTATUS(status);
    if (lseek(fd, start, SEEK_SET) != start || call_lockf_unlock(fd, 8)) return 26;
    if (close(fd) || unlink("lockf-target")) return 27;
    return 0;
}
#else
int main(void) { return 0; }
#endif
