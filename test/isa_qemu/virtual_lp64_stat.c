/* Sprint 1239: Linux LP64 stat record, independent of the chosen provider. */
#include <stddef.h>

#if defined(__linux__) && __SIZEOF_POINTER__ == 8
#if defined(ZEROCC_STAT_TYPES_FIRST)
#include <sys/types.h>
#include <time.h>
#endif
#include <sys/stat.h>
#if defined(ZEROCC_STAT_TYPES_SECOND)
#include <time.h>
#include <sys/types.h>
#endif

_Static_assert(_Alignof(struct stat) == 8, "stat alignment");
_Static_assert(offsetof(struct stat, st_dev) == 0 && offsetof(struct stat, st_ino) == 8,
               "stat device and inode offsets");
_Static_assert(offsetof(struct stat, st_size) == 48 && offsetof(struct stat, st_blksize) == 56 &&
               offsetof(struct stat, st_blocks) == 64, "stat size and block offsets");
_Static_assert(offsetof(struct stat, st_atim) == 72 && offsetof(struct stat, st_mtim) == 88 &&
               offsetof(struct stat, st_ctim) == 104, "stat timestamp offsets");
_Static_assert(sizeof(struct timespec) == 16 && offsetof(struct timespec, tv_nsec) == 8,
               "LP64 timespec layout");
#ifdef __x86_64__
_Static_assert(sizeof(struct stat) == 144 && sizeof(nlink_t) == 8 && sizeof(blksize_t) == 8,
               "x86-64 record and field widths");
_Static_assert(offsetof(struct stat, st_nlink) == 16 && offsetof(struct stat, st_mode) == 24 &&
               offsetof(struct stat, st_uid) == 28 && offsetof(struct stat, st_gid) == 32 &&
               offsetof(struct stat, st_rdev) == 40, "x86-64 mode, owner and device offsets");
#else
_Static_assert(sizeof(struct stat) == 128 && sizeof(nlink_t) == 4 && sizeof(blksize_t) == 4,
               "AArch64/RV64 record and field widths");
_Static_assert(offsetof(struct stat, st_mode) == 16 && offsetof(struct stat, st_nlink) == 20 &&
               offsetof(struct stat, st_uid) == 24 && offsetof(struct stat, st_gid) == 28 &&
               offsetof(struct stat, st_rdev) == 32, "AArch64/RV64 mode, owner and device offsets");
#endif
#define FIELD_TYPE(field, type) \
    _Static_assert(_Generic(((struct stat *)0)->field, type: 1, default: 0), "stat field: " #field)
FIELD_TYPE(st_dev, dev_t);
FIELD_TYPE(st_ino, ino_t);
FIELD_TYPE(st_nlink, nlink_t);
FIELD_TYPE(st_mode, mode_t);
FIELD_TYPE(st_uid, uid_t);
FIELD_TYPE(st_gid, gid_t);
FIELD_TYPE(st_rdev, dev_t);
FIELD_TYPE(st_size, off_t);
FIELD_TYPE(st_blksize, blksize_t);
FIELD_TYPE(st_blocks, blkcnt_t);
FIELD_TYPE(st_atim, struct timespec);
FIELD_TYPE(st_mtim, struct timespec);
FIELD_TYPE(st_ctim, struct timespec);
#undef FIELD_TYPE
#endif

#if defined(ZEROCC_STAT_RUNTIME) && defined(__linux__) && __SIZEOF_POINTER__ == 8
#include <fcntl.h>
#include <unistd.h>

static int check(const struct stat *st) {
    if (!S_ISREG(st->st_mode) || (st->st_mode & 0777) != 0600 || !st->st_ino) return 1;
    if (st->st_size != 4294980001L || st->st_nlink != 1 || st->st_blksize <= 0) return 2;
    if (st->st_atim.tv_sec != 2210000000L || st->st_atim.tv_nsec != 123456789L) return 3;
    if (st->st_mtim.tv_sec != 2230000000L || st->st_mtim.tv_nsec != 987654321L) return 4;
    if (st->st_atime != st->st_atim.tv_sec || st->st_mtime != st->st_mtim.tv_sec ||
        st->st_ctime != st->st_ctim.tv_sec) return 5;
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 2) return 10;
    int fd = open(argv[1], O_RDONLY);
    if (fd < 0) return 11;
    struct stat byfd;
    struct stat bypath;
    if (fstat(fd, &byfd) || stat(argv[1], &bypath) || close(fd)) return 12;
    int via_fd = check(&byfd), via_path = check(&bypath);
    if (via_fd) return 20 + via_fd;
    if (via_path) return 30 + via_path;
    if (byfd.st_ino != bypath.st_ino || byfd.st_dev != bypath.st_dev) return 13;
#ifdef ZEROCC_STAT_CONFIGURED_LSTAT
    struct stat sym;
    if (lstat("sample-link", &sym) || !S_ISLNK(sym.st_mode)) return 14;
#endif
    return 0;
}
#else
int main(void) { return 0; }
#endif
