/* Sprint 1236: fcntl.h owns the Linux 64-bit lock record and command numbers. */
#ifdef ZEROCC_SYS_FILE_FIRST
#include <sys/file.h>
#endif
#include <fcntl.h>
#include <stddef.h>
#ifdef ZEROCC_SYS_FILE_SECOND
#include <sys/file.h>
#endif

#ifdef __linux__
#if __SIZEOF_POINTER__ == 4
_Static_assert(F_GETLK == 12 && F_SETLK == 13 && F_SETLKW == 14, "ILP32 lock commands");
#else
_Static_assert(F_GETLK == 5 && F_SETLK == 6 && F_SETLKW == 7, "LP64 lock commands");
#endif
_Static_assert(F_RDLCK == 0 && F_WRLCK == 1 && F_UNLCK == 2, "lock kinds");
_Static_assert(_Generic(((struct flock *)0)->l_start, off_t: 1, default: 0), "start type");
_Static_assert(_Generic(((struct flock *)0)->l_len, off_t: 1, default: 0), "length type");
_Static_assert(_Generic(((struct flock *)0)->l_pid, pid_t: 1, default: 0), "PID type");
_Static_assert(sizeof(off_t) == 8 && sizeof(struct flock) == 32 && _Alignof(struct flock) == 8,
               "lock record shape");
_Static_assert(offsetof(struct flock, l_type) == 0 && offsetof(struct flock, l_whence) == 2 &&
               offsetof(struct flock, l_start) == 8 && offsetof(struct flock, l_len) == 16 &&
               offsetof(struct flock, l_pid) == 24, "lock record offsets");
#if defined(ZEROCC_SYS_FILE_FIRST) || defined(ZEROCC_SYS_FILE_SECOND)
_Static_assert(LOCK_SH == 1 && LOCK_EX == 2 && LOCK_NB == 4 && LOCK_UN == 8, "flock flags");
#endif
#endif

#ifdef ZEROCC_FCNTL_LOCK_QUERY
#include <unistd.h>

int range_is_locked(int fd, off_t start, off_t length) {
    struct flock lock = {.l_type = F_WRLCK, .l_whence = SEEK_SET, .l_start = start, .l_len = length};
    if (fcntl(fd, F_GETLK, &lock)) return -1;
    return lock.l_type != F_UNLCK;
}
#elif defined(ZEROCC_CONFIGURED_LOCK_DRIVER)
#include <sys/wait.h>
#include <unistd.h>

int range_is_locked(int fd, off_t start, off_t length);

int main(void) {
    int fd = open("lock-target", O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd < 0) return 10;
    const off_t start = ((off_t)1 << 32) + 43;
    struct flock lock = {.l_type = F_WRLCK, .l_whence = SEEK_SET, .l_start = start, .l_len = 11};
    if (fcntl(fd, F_SETLK, &lock)) return 11;
    pid_t child = fork();
    if (child < 0) return 12;
    if (child == 0) {
        if (range_is_locked(fd, start + 15, 1) != 0) _exit(13);
        if (range_is_locked(fd, start + 4, 1) != 1) _exit(14);
        _exit(0);
    }
    int status = 0;
    if (waitpid(child, &status, 0) != child || !WIFEXITED(status)) return 15;
    if (WEXITSTATUS(status)) return WEXITSTATUS(status);
    if (close(fd) || unlink("lock-target")) return 16;
    return 0;
}
#else
int main(void) { return 0; }
#endif
