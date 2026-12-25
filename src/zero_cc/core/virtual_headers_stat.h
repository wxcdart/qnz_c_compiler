#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_STAT_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_STAT_H

/* Owns the virtual sys/stat.h payload. Routing and record layouts stay unchanged. */
static inline const char *zc_builtin_stat_h(void) {
    return
        "#ifndef _SYS_STAT_H\n#define _SYS_STAT_H 1\n"
        "typedef __SIZE_TYPE__ size_t;\n"
        "typedef unsigned long dev_t;\n"
        "typedef unsigned long ino_t;\n"
        "typedef unsigned int mode_t;\n"
        /* glibc x86-64 struct stat layout (144 bytes) - the host stat()/
         * fstat() fill this exact shape, so the field offsets must match
         * (st_ino/st_nlink are read at runtime, e.g. by sqlite's
         * os_unix.c; the old simplified {st_mode,st_size,st_mtime} layout
         * had no test coverage for the field offsets). st_mtime keeps its
         * historical name but now sits at the real mtime-seconds offset. */
        "struct stat { unsigned long long st_dev; unsigned long long st_ino;\n"
        "  unsigned long long st_nlink; unsigned int st_mode; unsigned int st_uid;\n"
        "  unsigned int st_gid; int __pad0; unsigned long long st_rdev;\n"
        "  long long st_size; int st_blksize; int __pad1; long long st_blocks;\n"
        "  long long st_atime; long long __atime_nsec; long long st_mtime;\n"
        "  long long __mtime_nsec; long long st_ctime; long long __ctime_nsec;\n"
        "  int __unused[2]; int __tail[4]; };\n"
        "int stat(const char *path, struct stat *buf);\n"
        "int lstat(const char *path, struct stat *buf);\n"
        "int fstat(int fd, struct stat *buf);\n"
        "int mkdir(const char *path, int mode);\n"
        "int chmod(const char *path, int mode);\n"
        "#ifdef __linux__\n"
        "int fchmod(int fd, mode_t mode);\n"
#define ZC_STAT_FILE(ret, name, params) #ret " " #name #params ";\n"
#define ZC_UNISTD_OWNER(ret, name, params)
#include "zero_cc/core/virtual_headers_file_permissions.def"
#undef ZC_UNISTD_OWNER
#undef ZC_STAT_FILE
        "#endif\n"
        "#define S_ISREG(m) (((m) & 61440) == 32768)\n"
        "#define S_ISDIR(m) (((m) & 61440) == 16384)\n"
        "#define S_ISLNK(m) (((m) & 61440) == 40960)\n"
        "#define S_ISFIFO(m) (((m) & 61440) == 2048)\n"
        "#define S_ISCHR(m) (((m) & 61440) == 4096)\n"
        "#define S_IRWXU 493\n#define S_IRUSR 256\n#define S_IWUSR 128\n#define S_IXUSR 64\n"
        "#define S_IRWXG 56\n#define S_IRGRP 32\n#define S_IWGRP 16\n#define S_IXGRP 8\n"
        "#define S_IRWXO 7\n#define S_IROTH 4\n#define S_IWOTH 2\n#define S_IXOTH 1\n"
        "#endif\n";
}

#endif
