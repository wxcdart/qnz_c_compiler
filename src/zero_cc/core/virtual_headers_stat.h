#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_STAT_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_STAT_H

#include "zero_cc/core/virtual_headers_posix_stat_types.h"
#include "zero_cc/core/virtual_headers_posix_types.h"

/* Owns the virtual sys/stat.h payload. Routing stays in the preprocessor. */
static inline const char *zc_builtin_stat_h(void) {
    return
        "#ifndef _SYS_STAT_H\n#define _SYS_STAT_H 1\n"
        "typedef __SIZE_TYPE__ size_t;\n"
        "#if (" ZC_VIRTUAL_LINUX_LP64_STAT ") || (" ZC_VIRTUAL_LINUX_ILP32_TIME64 ")\n"
        "#if " ZC_VIRTUAL_LINUX_ILP32_TIME64 "\n"
        ZC_VIRTUAL_TIME64_DEVICE_TYPES
        ZC_VIRTUAL_TIME64_BLOCK_TYPES
        "#else\n"
        ZC_VIRTUAL_LP64_DEVICE_TYPES
        ZC_VIRTUAL_LP64_BLOCK_TYPES
        "#endif\n"
        ZC_VIRTUAL_LINUX_OFF_T
        ZC_VIRTUAL_LINUX_UID_T
        ZC_VIRTUAL_LINUX_GID_T
        "#if " ZC_VIRTUAL_LINUX_ILP32_TIME64 "\n"
        ZC_VIRTUAL_ILP32_TIMESPEC
        "#else\n"
        ZC_VIRTUAL_LP64_TIMESPEC
        "#endif\n"
        /* The standalone provider normalizes Linux ILP32 to musl's records. */
        "#if " ZC_VIRTUAL_LINUX_ARM_TIME64 "\n"
        "struct stat { dev_t st_dev; int __st_dev_padding; long __st_ino_truncated;\n"
        "  mode_t st_mode; nlink_t st_nlink; uid_t st_uid; gid_t st_gid;\n"
        "  dev_t st_rdev; int __st_rdev_padding; off_t st_size;\n"
        "  blksize_t st_blksize; blkcnt_t st_blocks;\n"
        "  struct { long tv_sec; long tv_nsec; } __st_atim32, __st_mtim32, __st_ctim32;\n"
        "  ino_t st_ino; struct timespec st_atim; struct timespec st_mtim; struct timespec st_ctim;\n"
        "};\n"
        "#else\n"
        "struct stat { dev_t st_dev; ino_t st_ino;\n"
        "#ifdef __x86_64__\n"
        "  nlink_t st_nlink; mode_t st_mode; uid_t st_uid; gid_t st_gid;\n"
        "  unsigned int __pad0; dev_t st_rdev;\n"
        "  off_t st_size; blksize_t st_blksize; blkcnt_t st_blocks;\n"
        "#else\n"
        "  mode_t st_mode; nlink_t st_nlink; uid_t st_uid; gid_t st_gid;\n"
        "  dev_t st_rdev; unsigned long long __pad;\n"
        "  off_t st_size; blksize_t st_blksize; int __pad2; blkcnt_t st_blocks;\n"
        "#endif\n"
        "  struct timespec st_atim; struct timespec st_mtim; struct timespec st_ctim;\n"
        "#ifdef __x86_64__\n  long __unused[3];\n#else\n  unsigned int __unused[2];\n#endif\n"
        "};\n"
        "#endif\n"
        "#define st_atime st_atim.tv_sec\n#define st_mtime st_mtim.tv_sec\n#define st_ctime st_ctim.tv_sec\n"
        "#else\n"
        "typedef unsigned long dev_t;\n"
        "typedef unsigned long ino_t;\n"
        "typedef unsigned int mode_t;\n"
        /* Preserve the existing non-Linux payload. */
        "struct stat { unsigned long long st_dev; unsigned long long st_ino;\n"
        "  unsigned long long st_nlink; unsigned int st_mode; unsigned int st_uid;\n"
        "  unsigned int st_gid; int __pad0; unsigned long long st_rdev;\n"
        "  long long st_size; int st_blksize; int __pad1; long long st_blocks;\n"
        "  long long st_atime; long long __atime_nsec; long long st_mtime;\n"
        "  long long __mtime_nsec; long long st_ctime; long long __ctime_nsec;\n"
        "  int __unused[2]; int __tail[4]; };\n"
        "#endif\n"
        "#if " ZC_VIRTUAL_LINUX_ARM_TIME64 "\n"
        "int stat(const char *path, struct stat *buf) __asm__(\"__stat_time64\");\n"
        "int lstat(const char *path, struct stat *buf) __asm__(\"__lstat_time64\");\n"
        "int fstat(int fd, struct stat *buf) __asm__(\"__fstat_time64\");\n"
        "#else\n"
        "int stat(const char *path, struct stat *buf);\n"
        "int lstat(const char *path, struct stat *buf);\n"
        "int fstat(int fd, struct stat *buf);\n"
        "#endif\n"
        "int mkdir(const char *path, mode_t mode);\n"
        "int chmod(const char *path, mode_t mode);\n"
        "#ifdef __linux__\n"
        "int fchmod(int fd, mode_t mode);\n"
#define ZC_STAT_FILE(ret, name, params) #ret " " #name #params ";\n"
#define ZC_UNISTD_OWNER(ret, name, params)
#include "zero_cc/core/virtual_headers_file_permissions.def"
#undef ZC_UNISTD_OWNER
#undef ZC_STAT_FILE
        "#endif\n"
        /* Sprint 1347: directory-relative and node calls. */
        "#if (" ZC_VIRTUAL_LINUX_LP64_STAT ") || (" ZC_VIRTUAL_LINUX_ILP32_TIME64 ")\n"
        "#if " ZC_VIRTUAL_LINUX_ARM_TIME64 "\n"
        "int fstatat(int, const char *, struct stat *, int) __asm__(\"__fstatat_time64\");\n"
        "int futimens(int, const struct timespec [2]) __asm__(\"__futimens_time64\");\n"
        "int utimensat(int, const char *, const struct timespec [2], int) __asm__(\"__utimensat_time64\");\n"
        "#else\n"
        "int fstatat(int, const char *, struct stat *, int);\n"
        "int futimens(int, const struct timespec [2]);\n"
        "int utimensat(int, const char *, const struct timespec [2], int);\n"
        "#endif\n"
        /* Musl's default feature set includes BSD and XOPEN. */
        "#if defined(_GNU_SOURCE) || defined(_BSD_SOURCE) || defined(_DEFAULT_SOURCE) || "
        "(!defined(_POSIX_SOURCE) && !defined(_POSIX_C_SOURCE) && !defined(_XOPEN_SOURCE) && !defined(__STRICT_ANSI__))\n"
        "int lchmod(const char *, mode_t);\n"
        "int mknod(const char *, mode_t, dev_t);\n"
        "int mknodat(int, const char *, mode_t, dev_t);\n"
        "#elif defined(_XOPEN_SOURCE)\n"
        "int mknod(const char *, mode_t, dev_t);\n"
        "int mknodat(int, const char *, mode_t, dev_t);\n"
        "#endif\n"
        "#endif\n"
        /* Sprint 1610: statx record and declaration, musl _GNU_SOURCE
         * layout (256 bytes, same on LP64 and ILP32). Fixed-width fields
         * spelled with builtin types; this payload has no stdint. */
        "#if defined(_GNU_SOURCE) && ((" ZC_VIRTUAL_LINUX_LP64_STAT ") || (" ZC_VIRTUAL_LINUX_ILP32_TIME64 "))\n"
        "struct statx_timestamp { long long tv_sec; unsigned int tv_nsec; int __pad; };\n"
        "struct statx { unsigned int stx_mask; unsigned int stx_blksize;\n"
        "  unsigned long long stx_attributes; unsigned int stx_nlink;\n"
        "  unsigned int stx_uid; unsigned int stx_gid; unsigned short stx_mode;\n"
        "  unsigned short __pad0[1]; unsigned long long stx_ino;\n"
        "  unsigned long long stx_size; unsigned long long stx_blocks;\n"
        "  unsigned long long stx_attributes_mask;\n"
        "  struct statx_timestamp stx_atime; struct statx_timestamp stx_btime;\n"
        "  struct statx_timestamp stx_ctime; struct statx_timestamp stx_mtime;\n"
        "  unsigned int stx_rdev_major; unsigned int stx_rdev_minor;\n"
        "  unsigned int stx_dev_major; unsigned int stx_dev_minor;\n"
        "  unsigned long long stx_mnt_id; unsigned int stx_dio_mem_align;\n"
        "  unsigned int stx_dio_offset_align; unsigned long long stx_subvol;\n"
        "  unsigned int stx_atomic_write_unit_min;\n"
        "  unsigned int stx_atomic_write_unit_max;\n"
        "  unsigned int stx_atomic_write_segments_max; unsigned int __pad1[1];\n"
        "  unsigned long long __pad2[9]; };\n"
        "int statx(int, const char *__restrict, int, unsigned int, struct statx *__restrict);\n"
        "#endif\n"
        "#define S_ISREG(m) (((m) & 61440) == 32768)\n"
        "#define S_ISDIR(m) (((m) & 61440) == 16384)\n"
        "#define S_ISLNK(m) (((m) & 61440) == 40960)\n"
        "#define S_ISFIFO(m) (((m) & 61440) == 4096)\n"
        "#define S_ISCHR(m) (((m) & 61440) == 8192)\n"
        "#define S_IRWXU 448\n#define S_IRUSR 256\n#define S_IWUSR 128\n#define S_IXUSR 64\n"
        "#define S_IRWXG 56\n#define S_IRGRP 32\n#define S_IWGRP 16\n#define S_IXGRP 8\n"
        "#define S_IRWXO 7\n#define S_IROTH 4\n#define S_IWOTH 2\n#define S_IXOTH 1\n"
        "#endif\n";
}

#endif
