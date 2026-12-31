#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_FILE_CONTROL_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_FILE_CONTROL_H

#include "zero_cc/core/virtual_headers_file_lockf.h"
#include "zero_cc/core/virtual_headers_posix_types.h"

/* File-control payloads. Header selection stays in the preprocessor. */
static inline const char *zc_builtin_fcntl_h(void) {
    return
        "#ifndef _FCNTL_H\n#define _FCNTL_H 1\n"
        "typedef __SIZE_TYPE__ size_t;\n"
        "int open(const char *path, int flags, ...);\n"
        "#ifdef __linux__\n"
        "int openat(int fd, const char *path, int flags, ...);\n"
        "#define AT_FDCWD (-100)\n"
        "#define AT_SYMLINK_NOFOLLOW 0x100\n"
        "#define AT_REMOVEDIR 0x200\n"
        "#define AT_SYMLINK_FOLLOW 0x400\n"
        "#define AT_EACCESS 0x200\n"
        "#endif\n"
        "#ifndef __linux__\nint creat(const char *path, int mode);\n#endif\n"
        "#define O_RDONLY 0\n#define O_WRONLY 1\n#define O_RDWR 2\n"
        "#define O_CREAT 64\n#define O_EXCL 128\n#define O_TRUNC 512\n#define O_APPEND 1024\n"
        "#define O_NONBLOCK 2048\n"
        "#define F_RDLCK 0\n#define F_WRLCK 1\n#define F_UNLCK 2\n"
        "#ifdef __linux__\n"
        /* Linux ILP32 uses fcntl64 command numbers with this 64-bit record. */
        "#if __SIZEOF_POINTER__ == 4\n"
        "#define F_GETLK 12\n#define F_SETLK 13\n#define F_SETLKW 14\n"
        "#else\n"
        "#define F_GETLK 5\n#define F_SETLK 6\n#define F_SETLKW 7\n"
        "#endif\n"
        ZC_VIRTUAL_LINUX_OFF_T
        ZC_VIRTUAL_LINUX_PID_T
        "#ifndef __DEFINED_mode_t\n"
        "typedef unsigned int mode_t;\n"
        "#define __DEFINED_mode_t\n"
        "#endif\n"
#define ZC_FCNTL_DECL(ret, name, params) #ret " " #name #params ";\n"
#include "zero_cc/core/virtual_headers_fcntl_declarations.def"
#undef ZC_FCNTL_DECL
#define ZC_FADVISE_DECL(ret, name, params) #ret " " #name #params ";\n"
#define ZC_FADVISE_FLAG(name, value) "#define " #name " " #value "\n"
#include "zero_cc/core/virtual_headers_file_advice.def"
#undef ZC_FADVISE_FLAG
#undef ZC_FADVISE_DECL
        "#if " ZC_FILE_LOCKF_EXT_VISIBLE "\n"
#define ZC_LOCKF_DECL(ret, name, params) #ret " " #name #params ";\n"
#define ZC_LOCKF_OP(name, value) "#define " #name " " #value "\n"
#include "zero_cc/core/virtual_headers_file_lockf.def"
#undef ZC_LOCKF_OP
#undef ZC_LOCKF_DECL
        "#endif\n"
        "struct flock { short l_type; short l_whence; off_t l_start;"
        " off_t l_len; pid_t l_pid; };\n"
        "#ifdef _GNU_SOURCE\n"
        "struct file_handle { unsigned handle_bytes; int handle_type; unsigned char f_handle[]; };\n"
        "struct f_owner_ex { int type; pid_t pid; };\n"
        "#endif\n"
        "#else\n"
        "#define F_GETLK 5\n#define F_SETLK 6\n#define F_SETLKW 7\n"
        "#include <sys/file.h>\n"
        "#endif\n"
        "#endif\n";
}

static inline const char *zc_builtin_sys_file_h(void) {
    return
        "#ifndef _SYS_FILE_H\n#define _SYS_FILE_H 1\n"
        "#ifdef __linux__\n"
        "#define LOCK_SH 1\n#define LOCK_EX 2\n#define LOCK_NB 4\n#define LOCK_UN 8\n"
        "#else\n"
        /* The non-Linux virtual compatibility surface is unchanged. */
        "#ifndef F_RDLCK\n#define F_RDLCK 0\n#define F_WRLCK 1\n#define F_UNLCK 2\n"
        "#define F_GETLK 5\n#define F_SETLK 6\n#define F_SETLKW 7\n#define LOCK_SH 1\n"
        "#define LOCK_EX 2\n#define LOCK_NB 4\n#define LOCK_UN 8\n#endif\n"
        "struct flock { short l_type; short l_whence; long long l_start;\n"
        "  long long l_len; int l_pid; };\n"
        "#endif\n"
        "int flock(int fd, int operation);\n"
        "#endif\n";
}

#endif
