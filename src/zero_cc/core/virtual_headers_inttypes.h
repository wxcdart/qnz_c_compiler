#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_INTTYPES_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_INTTYPES_H

/* Owns the virtual inttypes.h payload. Routing stays in the preprocessor. */
static inline const char *zc_builtin_inttypes_h(void) {
    return
        /* The stdint types plus PRI* formatting macros. */
        "#ifndef _INTTYPES_H\n#define _INTTYPES_H 1\n"
        "#include <stdint.h>\n"
        "#define PRId8 \"hd\"\n#define PRId16 \"hd\"\n#define PRId32 \"d\"\n#define PRId64 \"ld\"\n"
        "#define PRIu8 \"hu\"\n#define PRIu16 \"hu\"\n#define PRIu32 \"u\"\n#define PRIu64 \"lu\"\n"
        "#define PRIx8 \"hx\"\n#define PRIx16 \"hx\"\n#define PRIx32 \"x\"\n#define PRIx64 \"lx\"\n"
        "#define PRIX8 \"hX\"\n#define PRIX16 \"hX\"\n#define PRIX32 \"X\"\n#define PRIX64 \"lX\"\n"
        "#define SCNd8 \"hd\"\n#define SCNd16 \"hd\"\n#define SCNd32 \"d\"\n#define SCNd64 \"ld\"\n"
        "#define SCNu8 \"hu\"\n#define SCNu16 \"hu\"\n#define SCNu32 \"u\"\n#define SCNu64 \"lu\"\n"
        "#define SCNx8 \"hx\"\n#define SCNx16 \"hx\"\n#define SCNx32 \"x\"\n#define SCNx64 \"lx\"\n"
        /* Musl's library functions; hosted Linux only. */
        "#ifdef __linux__\n"
        "#ifndef __DEFINED_wchar_t\ntypedef __WCHAR_TYPE__ wchar_t;\n#define __DEFINED_wchar_t\n#endif\n"
        "typedef struct { intmax_t quot, rem; } imaxdiv_t;\n"
        "intmax_t imaxabs(intmax_t);\n"
        "imaxdiv_t imaxdiv(intmax_t, intmax_t);\n"
        "intmax_t strtoimax(const char *, char **, int);\n"
        "uintmax_t strtoumax(const char *, char **, int);\n"
        "intmax_t wcstoimax(const wchar_t *, wchar_t **, int);\n"
        "uintmax_t wcstoumax(const wchar_t *, wchar_t **, int);\n"
        "#endif\n"
        "#endif\n";
}

#endif
