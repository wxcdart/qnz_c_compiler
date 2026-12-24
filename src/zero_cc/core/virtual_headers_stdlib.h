#ifndef ZERO_CC_CORE_VIRTUAL_HEADERS_STDLIB_H
#define ZERO_CC_CORE_VIRTUAL_HEADERS_STDLIB_H

/* Text served by the virtual <stdlib.h> dispatcher. */
static inline const char *zc_builtin_stdlib_h(void) {
    return
        "#ifndef _STDLIB_H\n#define _STDLIB_H 1\n"
        "typedef unsigned long size_t;\n"
        "void* malloc(size_t size);\nvoid free(void* ptr);\nvoid* calloc(size_t nmemb, size_t size);\n"
        "void* aligned_alloc(size_t alignment, size_t size);\nvoid* realloc(void* ptr, size_t size);\nvoid exit(int status);\nint atexit(void (*func)(void));\nint system(const char *command);\n"
        "_Noreturn void _Exit(int status);\nint at_quick_exit(void (*func)(void));\n_Noreturn void quick_exit(int status);\n"
        "void zeroc_rt_leak_ignore(void *ptr);\n"
        "long long strtoll(const char *nptr, char **endptr, int base);\nlong strtol(const char *nptr, char **endptr, int base);\n"
        "unsigned long strtoul(const char *nptr, char **endptr, int base);\ndouble strtod(const char *nptr, char **endptr);\n"
        "float strtof(const char *nptr, char **endptr);\n"
        "unsigned long long strtoull(const char *nptr, char **endptr, int base);\nlong long atoll(const char *nptr);\n"
        "long atol(const char *nptr);\ndouble atof(const char *nptr);\nvoid abort(void);\n"
        "char* getenv(const char *name);\n"
        "#if defined(_POSIX_SOURCE) || defined(_POSIX_C_SOURCE) || defined(_XOPEN_SOURCE) || defined(_GNU_SOURCE) || defined(_BSD_SOURCE) || defined(_DEFAULT_SOURCE) || defined(_ALL_SOURCE) || !defined(__STRICT_ANSI__)\n"
        "int setenv(const char *name, const char *value, int replace);\n"
        "int unsetenv(const char *name);\n"
        "int getsubopt(char **option, char *const *keys, char **value);\n"
        "int rand_r(unsigned int *state);\n"
        "char *mkdtemp(char *path);\nint mkstemp(char *path);\nint mkostemp(char *path, int flags);\n"
        "#endif\n"
        "#if defined(_XOPEN_SOURCE) || defined(_GNU_SOURCE) || defined(_BSD_SOURCE) || defined(_DEFAULT_SOURCE) || defined(_ALL_SOURCE) || (!defined(_POSIX_SOURCE) && !defined(_POSIX_C_SOURCE) && !defined(__STRICT_ANSI__))\n"
        "int putenv(char *string);\n"
        "long a64l(const char *string);\nchar *l64a(long value);\n"
        "long random(void);\nvoid srandom(unsigned int seed);\n"
        "int posix_openpt(int flags);\nint grantpt(int fd);\nint unlockpt(int fd);\nchar *ptsname(int fd);\n"
        "#endif\n"
        "#if defined(_GNU_SOURCE) || defined(_BSD_SOURCE) || defined(_DEFAULT_SOURCE) || defined(_ALL_SOURCE) || (!defined(_POSIX_SOURCE) && !defined(_POSIX_C_SOURCE) && !defined(_XOPEN_SOURCE) && !defined(__STRICT_ANSI__))\n"
        "int clearenv(void);\n"
        "int mkstemps(char *path, int suffix_length);\nint mkostemps(char *path, int suffix_length, int flags);\n"
        "int getloadavg(double *values, int count);\n"
        "#endif\n"
        "char* realpath(const char *path, char *resolved_path);\n"
        "void* qsort(void *base, size_t nmemb, size_t size, int (*compar)(const void *, const void *));\n"
        "void* bsearch(const void *key, const void *base, size_t nmemb, size_t size, int (*compar)(const void *, const void *));\n"
        "int atoi(const char *nptr);\nint abs(int j);\nint labs(long j);\nint llabs(long long j);\n"
        "char* tmpnam(char *s);\nint rand(void);\nvoid srand(unsigned int seed);\n"
        "#define EXIT_SUCCESS 0\n#define EXIT_FAILURE 1\n"
        "#define RAND_MAX 2147483647\n"
        "typedef struct { int quot; int rem; } div_t;\n"
        "typedef struct { long quot; long rem; } ldiv_t;\n"
        "typedef struct { long long quot; long long rem; } lldiv_t;\n"
        "div_t div(int numer, int denom);\nldiv_t ldiv(long numer, long denom);\n"
        "lldiv_t lldiv(long long numer, long long denom);\n"
        "#endif\n";
}

#endif
