#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_UNISTD_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_UNISTD_H

#include "zero_cc/core/virtual_headers_file_lockf.h"
#include "zero_cc/core/virtual_headers_alltypes.h"
#include "zero_cc/core/virtual_headers_posix_types.h"

/* musl features.h: which profiles see BSD, XSI and legacy usleep names. */
#define ZC_UNISTD_BSD \
    "defined(_GNU_SOURCE) || defined(_BSD_SOURCE) || defined(_DEFAULT_SOURCE) || " \
    "defined(_ALL_SOURCE) || (!defined(_POSIX_SOURCE) && !defined(_POSIX_C_SOURCE) && " \
    "!defined(_XOPEN_SOURCE) && !defined(__STRICT_ANSI__))"
#define ZC_UNISTD_XSI ZC_UNISTD_BSD " || defined(_XOPEN_SOURCE)"
#define ZC_UNISTD_USLEEP ZC_UNISTD_BSD " || (defined(_XOPEN_SOURCE) && _XOPEN_SOURCE+0 < 700)"

/* Owns the virtual unistd.h payload. Header routing stays in the preprocessor. */
static inline const char *zc_builtin_unistd_h(void) {
    return
        "#ifndef _UNISTD_H\n#define _UNISTD_H 1\n"
        "typedef __SIZE_TYPE__ size_t;\n"
        ZC_VIRTUAL_POSIX_SSIZE_T
        ZC_VIRTUAL_POSIX_OFF_T
        ZC_TYPE_USECONDS_T
        "#if defined(__linux__) && (defined(_XOPEN_SOURCE) || " ZC_FILE_LOCKF_EXT_VISIBLE ")\n"
#define ZC_LOCKF_DECL(ret, name, params) #ret " " #name #params ";\n"
#define ZC_LOCKF_OP(name, value) "#define " #name " " #value "\n"
#include "zero_cc/core/virtual_headers_file_lockf.def"
#undef ZC_LOCKF_OP
#undef ZC_LOCKF_DECL
        "#endif\n"
        "#define SEEK_SET 0\n#define SEEK_CUR 1\n#define SEEK_END 2\n"
        "#define R_OK 4\n#define W_OK 2\n#define X_OK 1\n#define F_OK 0\n"
        "#ifdef __linux__\n"
#define ZC_STREAM_IO(ret, name, params) #ret " " #name #params ";\n"
#include "zero_cc/core/virtual_headers_unistd_stream_io.def"
#undef ZC_STREAM_IO
        "#else\n"
        "int write(int fd, const void *buf, size_t count);\n"
        "int read(int fd, void *buf, size_t count);\n"
        "#endif\n"
        "int close(int fd);\n"
        "#ifdef __linux__\n"
        ZC_VIRTUAL_LINUX_PID_T
        ZC_VIRTUAL_LINUX_GETEUID
        "pid_t getpid(void);\n"
        ZC_VIRTUAL_LINUX_GID_T
#define ZC_UNISTD_ID(ret, name, params) #ret " " #name #params ";\n"
#include "zero_cc/core/virtual_headers_unistd_ids.def"
#undef ZC_UNISTD_ID
        "#else\nlong getpid(void);\nint geteuid(void);\n#endif\n"
        "#ifdef __linux__\n"
        "int faccessat(int fd, const char *path, int mode, int flags);\n"
        "int fchdir(int fd);\n"
        "int link(const char *oldpath, const char *newpath);\n"
        "int linkat(int oldfd, const char *oldpath, int newfd, const char *newpath, int flags);\n"
        "ssize_t readlinkat(int fd, const char *path, char *buf, size_t size);\n"
        "int symlinkat(const char *target, int fd, const char *linkpath);\n"
        "int unlinkat(int fd, const char *path, int flags);\n"
#define ZC_UNISTD_FD(ret, name, params) #ret " " #name #params ";\n"
#include "zero_cc/core/virtual_headers_unistd_fd.def"
#undef ZC_UNISTD_FD
#define ZC_UNISTD_CONFIG(name, value) "#define " #name " " #value "\n"
#include "zero_cc/core/virtual_headers_unistd_config.def"
#undef ZC_UNISTD_CONFIG
#define ZC_UNISTD_EXEC(ret, name, params) #ret " " #name #params ";\n"
#define ZC_UNISTD_NORETURN(ret, name, params) "_Noreturn " ZC_UNISTD_EXEC(ret, name, params)
#include "zero_cc/core/virtual_headers_unistd_exec.def"
#undef ZC_UNISTD_NORETURN
#undef ZC_UNISTD_EXEC
#define ZC_UNISTD_POSIX(ret, name, params) #ret " " #name #params ";\n"
#define ZC_UNISTD_IF(profile) "#if " ZC_UNISTD_##profile "\n"
#define ZC_UNISTD_END "#endif\n"
#include "zero_cc/core/virtual_headers_unistd_posix.def"
#undef ZC_UNISTD_END
#undef ZC_UNISTD_IF
#undef ZC_UNISTD_POSIX
        "#endif\n"
        "int access(const char *path, int mode);\n"
        "int pipe(int pipefd[2]);\n"
        "int dup(int oldfd);\n"
        "int dup2(int oldfd, int newfd);\n"
        "typedef __INTPTR_TYPE__ intptr_t;\n"
        "void *sbrk(intptr_t incr);\n"
        "int fsync(int fd);\n"
        "int fdatasync(int fd);\n"
        "long sysconf(int name);\n"
        "#if defined(_GNU_SOURCE) || defined(_BSD_SOURCE) || defined(_DEFAULT_SOURCE) || defined(_ALL_SOURCE) || (!defined(_POSIX_SOURCE) && !defined(_POSIX_C_SOURCE) && !defined(_XOPEN_SOURCE) && !defined(__STRICT_ANSI__))\n"
        "int getpagesize(void);\nint getdtablesize(void);\n"
        "#endif\n"
        "int unlink(const char *path);\n"
        "int symlink(const char *target, const char *linkpath);\n"
        "ssize_t readlink(const char *path, char *buf, size_t bufsiz);\n"
        "char *getcwd(char *buf, size_t size);\n"
        "off_t lseek(int fd, off_t offset, int whence);\n"
        "#ifdef __linux__\n"
#define ZC_POSITIONED_IO(ret, name, params) #ret " " #name #params ";\n"
#include "zero_cc/core/virtual_headers_unistd_positioned_io.def"
#undef ZC_POSITIONED_IO
        "#else\n"
        "long pread(int fd, void *buf, long count, off_t offset);\n"
        "#endif\n"
        "long pread64(int fd, void *buf, long count, long offset);\n"
        "#ifndef __linux__\n"
        "long pwrite(int fd, const void *buf, long count, off_t offset);\n"
        "#endif\n"
        "long pwrite64(int fd, const void *buf, long count, long offset);\n"
        "int ftruncate(int fd, off_t length);\n"
        "#ifndef __linux__\n"
        "int fcntl(int fd, int cmd, ...);\n"
        "#endif\n"
        "#ifdef __linux__\n"
        "int fchown(int fd, uid_t owner, gid_t group);\n"
#define ZC_UNISTD_OWNER(ret, name, params) #ret " " #name #params ";\n"
#define ZC_STAT_FILE(ret, name, params)
#include "zero_cc/core/virtual_headers_file_permissions.def"
#undef ZC_STAT_FILE
#undef ZC_UNISTD_OWNER
        "#else\n"
        "int fchmod(int fd, int mode);\n"
        "int fchown(int fd, int owner, int group);\n"
        "#endif\n"
        "int rmdir(const char *path);\n"
        "#ifndef __linux__\n"
        "int posix_fallocate(int fd, long offset, long len);\n"
        "#endif\n"
        "int isatty(int fd);\n"
        "int chdir(const char *path);\n"
        "extern int optind;\nextern char* optarg;\n"
        "int getopt(int argc, char *const *argv, const char *optstring);\n"
        "#define _SC_PAGESIZE 30\n#define _SC_NPROCESSORS_CONF 84\n#define _SC_NPROCESSORS_ONLN 84\n"
        "#define F_OK 0\n#define R_OK 4\n#define W_OK 2\n#define X_OK 1\n"
        "#define STDIN_FILENO 0\n#define STDOUT_FILENO 1\n#define STDERR_FILENO 2\n"
        "#endif\n";
}

#endif
