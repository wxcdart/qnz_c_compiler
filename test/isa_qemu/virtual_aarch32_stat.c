/* Sprint 1241: AArch32 stat ABI for configured musl and standalone zero_rt. */
#if defined(__linux__) && defined(__arm__)
#include <stddef.h>
#if defined(ZEROCC_STAT_TYPES_FIRST)
#include <sys/types.h>
#include <time.h>
#endif
#include <sys/stat.h>
#if defined(ZEROCC_STAT_TYPES_SECOND)
#include <time.h>
#include <sys/types.h>
#endif

_Static_assert(sizeof(struct stat) == 152 && _Alignof(struct stat) == 8, "stat record");
_Static_assert(offsetof(struct stat, st_dev) == 0 && offsetof(struct stat, st_ino) == 96 &&
               offsetof(struct stat, st_mode) == 16 && offsetof(struct stat, st_nlink) == 20 &&
               offsetof(struct stat, st_uid) == 24 && offsetof(struct stat, st_gid) == 28 &&
               offsetof(struct stat, st_rdev) == 32 && offsetof(struct stat, st_size) == 48 &&
               offsetof(struct stat, st_blksize) == 56 && offsetof(struct stat, st_blocks) == 64,
               "stat metadata offsets");
_Static_assert(offsetof(struct stat, st_atim) == 104 && offsetof(struct stat, st_mtim) == 120 &&
               offsetof(struct stat, st_ctim) == 136, "stat time offsets");
_Static_assert(sizeof(struct timespec) == 16 && _Alignof(struct timespec) == 8 &&
               offsetof(struct timespec, tv_nsec) == 8, "time64 timespec layout");
#define FIELD_TYPE(field, type) \
    _Static_assert(_Generic(((struct stat *)0)->field, type: 1, default: 0), "stat field: " #field)
FIELD_TYPE(st_dev, unsigned long long);
FIELD_TYPE(st_ino, unsigned long long);
FIELD_TYPE(st_mode, unsigned int);
FIELD_TYPE(st_nlink, unsigned int);
FIELD_TYPE(st_uid, uid_t);
FIELD_TYPE(st_gid, gid_t);
FIELD_TYPE(st_rdev, unsigned long long);
FIELD_TYPE(st_size, long long);
FIELD_TYPE(st_blksize, long);
FIELD_TYPE(st_blocks, long long);
FIELD_TYPE(st_atim, struct timespec);
FIELD_TYPE(st_mtim, struct timespec);
FIELD_TYPE(st_ctim, struct timespec);
#undef FIELD_TYPE
#endif

#if defined(ZEROCC_STAT_RUNTIME) && defined(__linux__) && defined(__arm__)
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

static int check(const struct stat *st) {
    if (!S_ISREG(st->st_mode) || (st->st_mode & 0777) != 0600 || !st->st_ino) return 1;
    if (st->st_size != 4294980001LL || st->st_nlink != 1 || st->st_blksize <= 0) return 2;
    if (st->st_atim.tv_sec != 2210000000LL || st->st_atim.tv_nsec != 123456789L) return 3;
    if (st->st_mtim.tv_sec != 2230000000LL || st->st_mtim.tv_nsec != 987654321L) return 4;
    if ((unsigned long)st->__st_atim32.tv_sec != 2210000000UL ||
        (unsigned long)st->__st_mtim32.tv_sec != 2230000000UL ||
        st->__st_atim32.tv_nsec != 123456789L || st->__st_mtim32.tv_nsec != 987654321L) return 6;
    if (st->st_atime != st->st_atim.tv_sec || st->st_mtime != st->st_mtim.tv_sec ||
        st->st_ctime != st->st_ctim.tv_sec || st->st_ctime <= 0) return 5;
    return 0;
}

static int failed_as(int rc, int why) {
#ifdef ZEROCC_STAT_RAW
    return rc == -why && errno == EBUSY;
#else
    return rc == -1 && errno == why;
#endif
}

int main(int argc, char **argv) {
    if (argc != 2) return 10;
    int fd = open(argv[1], O_RDONLY);
    if (fd < 0) return 11;
    struct stat byfd, bypath;
    if (fstat(fd, &byfd) || stat(argv[1], &bypath) || close(fd)) return 12;
    int via_fd = check(&byfd), via_path = check(&bypath);
    if (via_fd) return 20 + via_fd;
    if (via_path) return 30 + via_path;
    if (byfd.st_ino != bypath.st_ino || byfd.st_dev != bypath.st_dev ||
        byfd.st_ctim.tv_sec != bypath.st_ctim.tv_sec ||
        byfd.st_ctim.tv_nsec != bypath.st_ctim.tv_nsec) return 13;
    if (stat("sample-link", &bypath) || byfd.st_ino != bypath.st_ino) return 14;
#ifndef ZEROCC_STAT_RAW
    if (lstat("sample-link", &bypath) || !S_ISLNK(bypath.st_mode)) return 15;
#endif
    bypath.st_size = -77;
    errno = EBUSY;
    if (!failed_as(stat("missing-child", &bypath), ENOENT) || bypath.st_size != -77) return 40;
    errno = EBUSY;
    if (!failed_as(fstat(fd, &bypath), EBADF) || bypath.st_size != -77) return 41;
    errno = EBUSY;
    if (!failed_as(fstat(-100, &bypath), EBADF) || bypath.st_size != -77) return 42;
    return 0;
}
#else
int main(void) { return 0; }
#endif
