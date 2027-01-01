#ifndef ZERO_CC_DRIVER_LLP64_DEFINES_H
#define ZERO_CC_DRIVER_LLP64_DEFINES_H

/* Sprint 1583: Windows x86-64 is LLP64 (4-byte long, 8-byte pointers,
 * 2-byte unsigned wchar_t), not LP64 Linux. Override the LP64 builtin
 * macros and define the MinGW-w64/UCRT target macros; -mabi=ms alone
 * (Linux target, ms_abi functions) does not select this. */
static void add_llp64_defines(ZeroCCDefines *d) {
    static const char *const kv[][2] = {
        {"_WIN32","1"},{"_WIN64","1"},{"__MINGW32__","1"},{"__MINGW64__","1"},{"_UCRT","1"},
        {"__MSVCRT_VERSION__","0xE00"},{"__LONG_MAX__","2147483647L"},{"__LONG_MIN__","(-2147483647L-1)"},
        {"__LONG_WIDTH__","32"},{"LONG_MAX","2147483647L"},{"LONG_MIN","(-2147483647L-1)"},
        {"LONG_WIDTH","32"},{"__SIZEOF_LONG__","4"},{"__SIZE_MAX__","18446744073709551615ULL"},
        {"__PTRDIFF_MAX__","9223372036854775807LL"},{"__INTPTR_MAX__","9223372036854775807LL"},
        {"__UINTPTR_MAX__","18446744073709551615ULL"},{"__INTMAX_MAX__","9223372036854775807LL"},
        {"__UINTMAX_MAX__","18446744073709551615ULL"},{"__SIZE_TYPE__","unsigned long long"},
        {"__PTRDIFF_TYPE__","long long"},{"__INTPTR_TYPE__","long long"},
        {"__UINTPTR_TYPE__","unsigned long long"},{"__INTMAX_TYPE__","long long"},
        {"__UINTMAX_TYPE__","unsigned long long"},{"__INT64_TYPE__","long long"},
        {"__UINT64_TYPE__","unsigned long long"},{"__INT_LEAST64_TYPE__","long long"},
        {"__UINT_LEAST64_TYPE__","unsigned long long"},{"__INT_FAST64_TYPE__","long long"},
        {"__UINT_FAST64_TYPE__","unsigned long long"},{"__WCHAR_TYPE__","unsigned short"},
        {"__WCHAR_WIDTH__","16"},{"__SIZEOF_WCHAR_T__","2"},{"__WCHAR_MAX__","0xffff"},
        {"__WCHAR_MIN__","0"},{"__WINT_TYPE__","unsigned int"},{"__SIZEOF_WINT_T__","4"},
    };
    static const char *const undef[] = {"__linux__", "__unix__", "__LP64__"};
    for (size_t k = 0; k < sizeof(kv) / sizeof(kv[0]); k++) {
        d->defs[d->count].name = strdup(kv[k][0]);
        d->defs[d->count].value = strdup(kv[k][1]);
        d->undef[d->count++] = 0;
    }
    for (size_t k = 0; k < sizeof(undef) / sizeof(undef[0]); k++) {
        d->defs[d->count].name = strdup(undef[k]);
        d->defs[d->count].value = NULL;
        d->undef[d->count++] = 1;
    }
}

#endif
