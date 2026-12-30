#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_DIRENT_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_DIRENT_H

#include "zero_cc/core/virtual_headers_alltypes.h"
#include "zero_cc/core/virtual_headers_posix_types.h"

/* A plain GNU dialect enables BSD unless the caller picked a feature profile. */
#define ZC_DIRENT_DEFAULT_BSD \
    "(!defined(_XOPEN_SOURCE) && !defined(_POSIX_SOURCE) && " \
    "!defined(_POSIX_C_SOURCE) && !defined(__STRICT_ANSI__))"
#define ZC_DIRENT_GNU_VISIBLE "defined(_GNU_SOURCE) || defined(_ALL_SOURCE)"
#define ZC_DIRENT_BSD_GNU_VISIBLE \
    ZC_DIRENT_GNU_VISIBLE " || defined(_BSD_SOURCE) || defined(_DEFAULT_SOURCE) || " \
    ZC_DIRENT_DEFAULT_BSD

/* Owns the virtual dirent.h payload; precedence stays in the preprocessor. */
static inline const char *zc_builtin_dirent_h(void) {
    return
        "#ifndef _DIRENT_H\n#define _DIRENT_H 1\n"
        /* All supported Linux musl targets share the same physical layout. */
        "#ifdef __linux__\n"
        "struct dirent { __UINT64_TYPE__ d_ino; __INT64_TYPE__ d_off;"
        " unsigned short d_reclen; unsigned char d_type;"
        " char d_name[256]; };\n"
        "#else\n"
        "struct dirent { long long d_ino; long long d_off;"
        " unsigned short d_reclen; unsigned char d_type;"
        " char d_name[256]; };\n"
        "#endif\n"
        "typedef struct __dirstream DIR;\n"
        "DIR* opendir(const char *name);\n"
        "struct dirent* readdir(DIR *dir);\n"
        "int closedir(DIR *dir);\n"
        "void rewinddir(DIR *dir);\n"
        /* Match musl features.h without exporting inferred feature macros. */
        "#if !defined(__linux__) || defined(_XOPEN_SOURCE) || " ZC_DIRENT_BSD_GNU_VISIBLE "\n"
        "void seekdir(DIR *dir, long loc);\nlong telldir(DIR *dir);\n"
        "#endif\n"
        "#ifdef __linux__\n"
        "typedef __SIZE_TYPE__ size_t;\n"
        ZC_VIRTUAL_LINUX_OFF_T
        ZC_TYPE("ino_t", "#if " ZC_VIRTUAL_LINUX_ILP32_TIME64 "\ntypedef unsigned long long ino_t;\n#else\ntypedef unsigned long ino_t;\n#endif")
        ZC_VIRTUAL_LINUX_SSIZE_T
        "typedef unsigned short reclen_t;\n"
        "struct posix_dent { __UINT64_TYPE__ d_ino; __INT64_TYPE__ d_off;"
        " reclen_t d_reclen; unsigned char d_type; char d_name[]; };\n"
#define ZC_DIRENT_DECL(ret, name, params) #ret " " #name #params ";\n"
#define ZC_DIRENT_BASE(ret, name, params) ZC_DIRENT_DECL(ret, name, params)
#define ZC_DIRENT_BSD_GNU(ret, name, params) \
    "#if " ZC_DIRENT_BSD_GNU_VISIBLE "\n" ZC_DIRENT_DECL(ret, name, params) "#endif\n"
#define ZC_DIRENT_GNU(ret, name, params) \
    "#if " ZC_DIRENT_GNU_VISIBLE "\n" ZC_DIRENT_DECL(ret, name, params) "#endif\n"
#include "zero_cc/core/virtual_headers_dirent.def"
#undef ZC_DIRENT_GNU
#undef ZC_DIRENT_BSD_GNU
#undef ZC_DIRENT_BASE
#undef ZC_DIRENT_DECL
        "#endif\n"
        "#endif\n";
}

#undef ZC_DIRENT_BSD_GNU_VISIBLE
#undef ZC_DIRENT_GNU_VISIBLE
#undef ZC_DIRENT_DEFAULT_BSD

#endif
