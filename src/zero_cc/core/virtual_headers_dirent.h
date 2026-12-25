#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_DIRENT_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_DIRENT_H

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
        "#if !defined(__linux__) || defined(_XOPEN_SOURCE) || defined(_GNU_SOURCE) || "
        "defined(_BSD_SOURCE) || defined(_ALL_SOURCE) || defined(_DEFAULT_SOURCE) || "
        "(!defined(_POSIX_SOURCE) && !defined(_POSIX_C_SOURCE) && !defined(__STRICT_ANSI__))\n"
        "void seekdir(DIR *dir, long loc);\nlong telldir(DIR *dir);\n"
        "#endif\n"
        "#endif\n";
}

#endif
