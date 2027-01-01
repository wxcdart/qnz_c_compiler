/* Predefined C dialect, platform, and compatibility macros. */
#include "zero_cc/core/preprocessor.h"
#include "zero_cc/core/utils.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/isa/target_traits.h"

void zero_cc_cpp_define_builtin_macros(ZeroCCPreprocessor *cpp, const char *std_version,
                                       ZcCppLongDoubleModel model) {
    zero_cc_cpp_define_obj(cpp, "__STDC__", "1");
    /* __STDC_VERSION__ follows the -std= dialect:
     *   c99/gnu99  -> 199901L (C99)
     *   c11/gnu11  -> 201112L (C11)
     *   c17/gnu17  -> 201112L (C17 is C11 + defect fixes)
     *   c23/gnu23  -> 202311L (C23)
     * The dialect only *enables* keywords and version macros; it never
     * *rejects* syntax (gnu89/C89 leniency wins for gate stability). */
    zero_cc_cpp_define_obj(cpp, "__STDC_VERSION__", std_version);
    zero_cc_cpp_define_obj(cpp, "__STDC_EMBED_NOT_FOUND__", "0");
    zero_cc_cpp_define_obj(cpp, "__STDC_EMBED_FOUND__", "1");
    zero_cc_cpp_define_obj(cpp, "__STDC_EMBED_EMPTY__", "2");
    /* __STDC_NO_COMPLEX__ must NOT be defined: _Complex float/double and
     * GNU integer _Complex are implemented (Sprint 85) - defining it made
     * `#ifdef __STDC_NO_COMPLEX__` take the wrong branch. Per C11/C23 it
     * is only defined when the feature is absent. */
    zero_cc_cpp_define_obj(cpp, "__zerocc__", "1");
    zero_cc_cpp_define_obj(cpp, "__ZEROCC__", "1");
    zero_cc_cpp_define_obj(cpp, "__GNUC__", "4");
    zero_cc_cpp_define_obj(cpp, "__GNUC_MINOR__", "7");
    zero_cc_cpp_define_obj(cpp, "__GNUC_PATCHLEVEL__", "0");
    zero_cc_cpp_define_obj(cpp, "__linux__", "1");
    zero_cc_cpp_define_obj(cpp, "__unix__", "1");
    /* GNU predefined: the assembler label prefix for this target (empty on
     * all supported Linux ISAs; `_` on macOS). Empty replacement: expands
     * to nothing. c-torture execute/builtins/{strstr,memops}-asm build the
     * `__asm("...")` symbol with ASMNAME(__USER_LABEL_PREFIX__, name) -
     * undefined, the identifier survives stringification and the symbol
     * becomes "__USER_LABEL_PREFIX__my_X". */
    zero_cc_cpp_define_obj(cpp, "__USER_LABEL_PREFIX__", "");
    zero_cc_cpp_define_obj(cpp, "NULL", "((void*)0)");
    /* C99 6.10.3.2 / 6.10.8 + GCC-style double-underscore predefined
     * macros (LP64 Linux, signed char). Literal values, not recursive:
     * the preprocessor does not self-reference macro definitions. */
    zero_cc_cpp_define_obj(cpp, "CHAR_BIT", "8");
    zero_cc_cpp_define_obj(cpp, "__CHAR_BIT__", "8");
    zero_cc_cpp_define_obj(cpp, "__CHAR_WIDTH__", "8");
    zero_cc_cpp_define_obj(cpp, "__SCHAR_MIN__", "(-128)");
    zero_cc_cpp_define_obj(cpp, "__SCHAR_MAX__", "127");
    zero_cc_cpp_define_obj(cpp, "__SCHAR_WIDTH__", "8");
    zero_cc_cpp_define_obj(cpp, "__CHAR_MIN__", "(-128)");
    zero_cc_cpp_define_obj(cpp, "__CHAR_MAX__", "127");
    zero_cc_cpp_define_obj(cpp, "__SHRT_MIN__", "(-32768)");
    zero_cc_cpp_define_obj(cpp, "__SHRT_MAX__", "32767");
    zero_cc_cpp_define_obj(cpp, "__SHRT_WIDTH__", "16");
    zero_cc_cpp_define_obj(cpp, "__INT_MAX__", "2147483647");
    zero_cc_cpp_define_obj(cpp, "__INT_MIN__", "(-2147483647-1)");
    zero_cc_cpp_define_obj(cpp, "__INT_WIDTH__", "32");
    zero_cc_cpp_define_obj(cpp, "__LONG_MAX__", "9223372036854775807L");
    zero_cc_cpp_define_obj(cpp, "__LONG_MIN__", "(-9223372036854775807L-1)");
    zero_cc_cpp_define_obj(cpp, "__LONG_WIDTH__", "64");
    zero_cc_cpp_define_obj(cpp, "__LONG_LONG_MAX__", "9223372036854775807LL");
    zero_cc_cpp_define_obj(cpp, "__LONG_LONG_MIN__", "(-9223372036854775807LL-1)");
    zero_cc_cpp_define_obj(cpp, "__LONG_LONG_WIDTH__", "64");
    zero_cc_cpp_define_obj(cpp, "__SIZE_MAX__", "18446744073709551615UL");
    zero_cc_cpp_define_obj(cpp, "__PTRDIFF_MAX__", "9223372036854775807L");
    zero_cc_cpp_define_obj(cpp, "__INTPTR_MAX__", "9223372036854775807L");
    zero_cc_cpp_define_obj(cpp, "__UINTPTR_MAX__", "18446744073709551615UL");
    zero_cc_cpp_define_obj(cpp, "__INTMAX_MAX__", "9223372036854775807L");
    zero_cc_cpp_define_obj(cpp, "__UINTMAX_MAX__", "18446744073709551615UL");
    zero_cc_cpp_define_obj(cpp, "__SIZEOF_SHORT__", "2");
    zero_cc_cpp_define_obj(cpp, "__SIZEOF_INT__", "4");
    zero_cc_cpp_define_obj(cpp, "__SIZEOF_LONG__", "8");
    zero_cc_cpp_define_obj(cpp, "__SIZEOF_LONG_LONG__", "8");
    zero_cc_cpp_define_obj(cpp, "__SIZEOF_FLOAT__", "4");
    zero_cc_cpp_define_obj(cpp, "__SIZEOF_DOUBLE__", "8");
    zero_cc_cpp_define_obj(cpp, "__SIZEOF_POINTER__", "8");
    zero_cc_cpp_define_obj(cpp, "__SIZEOF_SIZE_T__", "8");
    zero_cc_cpp_define_obj(cpp, "__SIZEOF_PTRDIFF_T__", "8");
    zero_cc_cpp_define_obj(cpp, "__SIZEOF_LONG_DOUBLE__", "16");
    zero_cc_cpp_define_obj(cpp, "__SIZEOF_WCHAR_T__", "4");
    zero_cc_cpp_define_obj(cpp, "__SIZEOF_WINT_T__", "4");
    zero_cc_cpp_define_obj(cpp, "__CHAR16_TYPE__", "unsigned short");
    zero_cc_cpp_define_obj(cpp, "__CHAR32_TYPE__", "unsigned int");
    /* GCC-style __*_TYPE__ macros (LP64 Linux). Undefined in the
     * preprocessor, these silently became `int` base types and
     * miscompiled stdint-style code (c-torture execute/pr42833). */
    zero_cc_cpp_define_obj(cpp, "__INT8_TYPE__", "signed char");
    zero_cc_cpp_define_obj(cpp, "__INT16_TYPE__", "short");
    zero_cc_cpp_define_obj(cpp, "__INT32_TYPE__", "int");
    zero_cc_cpp_define_obj(cpp, "__INT64_TYPE__", "long int");
    zero_cc_cpp_define_obj(cpp, "__UINT8_TYPE__", "unsigned char");
    zero_cc_cpp_define_obj(cpp, "__UINT16_TYPE__", "unsigned short");
    zero_cc_cpp_define_obj(cpp, "__UINT32_TYPE__", "unsigned int");
    zero_cc_cpp_define_obj(cpp, "__UINT64_TYPE__", "long unsigned int");
    zero_cc_cpp_define_obj(cpp, "__INT_LEAST8_TYPE__", "signed char");
    zero_cc_cpp_define_obj(cpp, "__INT_LEAST16_TYPE__", "short");
    zero_cc_cpp_define_obj(cpp, "__INT_LEAST32_TYPE__", "int");
    zero_cc_cpp_define_obj(cpp, "__INT_LEAST64_TYPE__", "long int");
    zero_cc_cpp_define_obj(cpp, "__UINT_LEAST8_TYPE__", "unsigned char");
    zero_cc_cpp_define_obj(cpp, "__UINT_LEAST16_TYPE__", "unsigned short");
    zero_cc_cpp_define_obj(cpp, "__UINT_LEAST32_TYPE__", "unsigned int");
    zero_cc_cpp_define_obj(cpp, "__UINT_LEAST64_TYPE__", "long unsigned int");
    /* Fast types follow the virtual <stdint.h>, which follows musl. */
    zero_cc_cpp_define_obj(cpp, "__INT_FAST8_TYPE__", "signed char");
    zero_cc_cpp_define_obj(cpp, "__INT_FAST16_TYPE__", "int");
    zero_cc_cpp_define_obj(cpp, "__INT_FAST32_TYPE__", "int");
    zero_cc_cpp_define_obj(cpp, "__INT_FAST64_TYPE__", "long int");
    zero_cc_cpp_define_obj(cpp, "__UINT_FAST8_TYPE__", "unsigned char");
    zero_cc_cpp_define_obj(cpp, "__UINT_FAST16_TYPE__", "unsigned int");
    zero_cc_cpp_define_obj(cpp, "__UINT_FAST32_TYPE__", "unsigned int");
    zero_cc_cpp_define_obj(cpp, "__UINT_FAST64_TYPE__", "long unsigned int");
    zero_cc_cpp_define_obj(cpp, "__INTMAX_TYPE__", "long int");
    zero_cc_cpp_define_obj(cpp, "__UINTMAX_TYPE__", "long unsigned int");
    zero_cc_cpp_define_obj(cpp, "__INTPTR_TYPE__", "long int");
    zero_cc_cpp_define_obj(cpp, "__UINTPTR_TYPE__", "long unsigned int");
    zero_cc_cpp_define_obj(cpp, "SCHAR_MIN", "(-128)");
    zero_cc_cpp_define_obj(cpp, "SCHAR_MAX", "127");
    zero_cc_cpp_define_obj(cpp, "CHAR_MIN", "(-128)");
    zero_cc_cpp_define_obj(cpp, "CHAR_MAX", "127");
    zero_cc_cpp_define_obj(cpp, "SHRT_MIN", "(-32768)");
    zero_cc_cpp_define_obj(cpp, "SHRT_MAX", "32767");
    zero_cc_cpp_define_obj(cpp, "INT_MIN", "(-2147483647-1)");
    zero_cc_cpp_define_obj(cpp, "INT_MAX", "2147483647");
    zero_cc_cpp_define_obj(cpp, "LONG_MIN", "(-9223372036854775807L-1)");
    zero_cc_cpp_define_obj(cpp, "LONG_MAX", "9223372036854775807L");
    zero_cc_cpp_define_obj(cpp, "SCHAR_WIDTH", "8");
    zero_cc_cpp_define_obj(cpp, "CHAR_WIDTH", "8");
    zero_cc_cpp_define_obj(cpp, "SHRT_WIDTH", "16");
    zero_cc_cpp_define_obj(cpp, "INT_WIDTH", "32");
    zero_cc_cpp_define_obj(cpp, "LONG_WIDTH", "64");
    /* FLT/DBL limits (C99 6.10.3.3 / 6.10.8, IEEE-754) */
    zero_cc_cpp_define_obj(cpp, "__FLT_RADIX__", "2");
    zero_cc_cpp_define_obj(cpp, "__FLT_MANT_DIG__", "24");
    zero_cc_cpp_define_obj(cpp, "__FLT_DIG__", "6");
    zero_cc_cpp_define_obj(cpp, "__FLT_DECIMAL_DIG__", "9");
    zero_cc_cpp_define_obj(cpp, "__FLT_EPSILON__", "1.19209289550781250000e-7F");
    zero_cc_cpp_define_obj(cpp, "__FLT_HAS_DENORM__", "1");
    zero_cc_cpp_define_obj(cpp, "__FLT_HAS_INFINITY__", "1");
    zero_cc_cpp_define_obj(cpp, "__FLT_HAS_QUIET_NAN__", "1");
    zero_cc_cpp_define_obj(cpp, "__FLT_MAX_EXP__", "128");
    zero_cc_cpp_define_obj(cpp, "__FLT_MIN_EXP__", "(-125)");
    zero_cc_cpp_define_obj(cpp, "__FLT_MAX_10_EXP__", "38");
    zero_cc_cpp_define_obj(cpp, "__FLT_MIN_10_EXP__", "(-37)");
    zero_cc_cpp_define_obj(cpp, "__FLT_MAX__", "3.40282346638528859812e+38F");
    zero_cc_cpp_define_obj(cpp, "__FLT_MIN__", "1.17549435082228750797e-38F");
    zero_cc_cpp_define_obj(cpp, "__FLT_DENORM_MIN__", "1.40129846432481707082e-45F");
    zero_cc_cpp_define_obj(cpp, "__DBL_RADIX__", "2");
    zero_cc_cpp_define_obj(cpp, "__DBL_MANT_DIG__", "53");
    zero_cc_cpp_define_obj(cpp, "__DBL_DIG__", "15");
    zero_cc_cpp_define_obj(cpp, "__DBL_DECIMAL_DIG__", "17");
    zero_cc_cpp_define_obj(cpp, "__DBL_EPSILON__", "2.22044604925031308085e-16");
    zero_cc_cpp_define_obj(cpp, "__DBL_HAS_DENORM__", "1");
    zero_cc_cpp_define_obj(cpp, "__DBL_HAS_INFINITY__", "1");
    zero_cc_cpp_define_obj(cpp, "__DBL_HAS_QUIET_NAN__", "1");
    zero_cc_cpp_define_obj(cpp, "__DBL_MAX_EXP__", "1024");
    zero_cc_cpp_define_obj(cpp, "__DBL_MIN_EXP__", "(-1021)");
    zero_cc_cpp_define_obj(cpp, "__DBL_MAX_10_EXP__", "308");
    zero_cc_cpp_define_obj(cpp, "__DBL_MIN_10_EXP__", "(-307)");
    zero_cc_cpp_define_obj(cpp, "__DBL_MAX__", "1.7976931348623157081452742373170435679807e+308");
    zero_cc_cpp_define_obj(cpp, "__DBL_MIN__", "2.22507385850720138309e-308");
    zero_cc_cpp_define_obj(cpp, "__DBL_DENORM_MIN__", "4.94065645841246544177e-324");
    /* Legacy limits; override together below for the extended models. */
    zero_cc_cpp_define_obj(cpp, "__LDBL_MANT_DIG__", "53");
    zero_cc_cpp_define_obj(cpp, "__LDBL_DIG__", "15");
    zero_cc_cpp_define_obj(cpp, "__LDBL_DECIMAL_DIG__", "17");
    zero_cc_cpp_define_obj(cpp, "__LDBL_EPSILON__", "2.22044604925031308085e-16L");
    zero_cc_cpp_define_obj(cpp, "__LDBL_HAS_DENORM__", "1");
    zero_cc_cpp_define_obj(cpp, "__LDBL_HAS_INFINITY__", "1");
    zero_cc_cpp_define_obj(cpp, "__LDBL_HAS_QUIET_NAN__", "1");
    zero_cc_cpp_define_obj(cpp, "__LDBL_MAX_EXP__", "1024");
    zero_cc_cpp_define_obj(cpp, "__LDBL_MIN_EXP__", "(-1021)");
    zero_cc_cpp_define_obj(cpp, "__LDBL_MAX_10_EXP__", "308");
    zero_cc_cpp_define_obj(cpp, "__LDBL_MIN_10_EXP__", "(-307)");
    zero_cc_cpp_define_obj(cpp, "__LDBL_MAX__", "1.7976931348623157081452742373170435679807e+308L");
    zero_cc_cpp_define_obj(cpp, "__LDBL_MIN__", "2.22507385850720138309e-308L");
    zero_cc_cpp_define_obj(cpp, "__LDBL_DENORM_MIN__", "4.94065645841246544177e-324L");
    zero_cc_cpp_define_obj(cpp, "__DECIMAL_DIG__", "17");
    zero_cc_cpp_define_obj(cpp, "FLT_RADIX", "2");
    zero_cc_cpp_define_obj(cpp, "FLT_MANT_DIG", "24");
    zero_cc_cpp_define_obj(cpp, "FLT_DIG", "6");
    zero_cc_cpp_define_obj(cpp, "FLT_EPSILON", "1.19209289550781250000e-7F");
    zero_cc_cpp_define_obj(cpp, "FLT_MAX_EXP", "128");
    zero_cc_cpp_define_obj(cpp, "FLT_MIN_EXP", "(-125)");
    zero_cc_cpp_define_obj(cpp, "FLT_MAX_10_EXP", "38");
    zero_cc_cpp_define_obj(cpp, "FLT_MIN_10_EXP", "(-37)");
    zero_cc_cpp_define_obj(cpp, "FLT_MAX", "3.40282346638528859812e+38F");
    zero_cc_cpp_define_obj(cpp, "FLT_MIN", "1.17549435082228750797e-38F");
    zero_cc_cpp_define_obj(cpp, "DBL_RADIX", "2");
    zero_cc_cpp_define_obj(cpp, "DBL_MANT_DIG", "53");
    zero_cc_cpp_define_obj(cpp, "DBL_DIG", "15");
    zero_cc_cpp_define_obj(cpp, "DBL_EPSILON", "2.22044604925031308085e-16");
    zero_cc_cpp_define_obj(cpp, "DBL_MAX_EXP", "1024");
    zero_cc_cpp_define_obj(cpp, "DBL_MIN_EXP", "(-1021)");
    zero_cc_cpp_define_obj(cpp, "DBL_MAX_10_EXP", "308");
    zero_cc_cpp_define_obj(cpp, "DBL_MIN_10_EXP", "(-307)");
    zero_cc_cpp_define_obj(cpp, "DBL_MAX", "1.7976931348623157081452742373170435679807e+308");
    zero_cc_cpp_define_obj(cpp, "DBL_MIN", "2.22507385850720138309e-308");
    zero_cc_cpp_define_obj(cpp, "LDBL_EPSILON", "2.22044604925031308085e-16L");
    zero_cc_cpp_define_obj(cpp, "LDBL_MAX_EXP", "1024");
    zero_cc_cpp_define_obj(cpp, "LDBL_MIN_EXP", "(-1021)");
    zero_cc_cpp_define_obj(cpp, "LDBL_MAX_10_EXP", "308");
    zero_cc_cpp_define_obj(cpp, "LDBL_MIN_10_EXP", "(-307)");
    zero_cc_cpp_define_obj(cpp, "LDBL_MAX", "1.7976931348623157081452742373170435679807e+308L");
    zero_cc_cpp_define_obj(cpp, "LDBL_MIN", "2.22507385850720138309e-308L");
    zero_cc_cpp_define_obj(cpp, "LDBL_MANT_DIG", "53");
    zero_cc_cpp_define_obj(cpp, "LDBL_DIG", "15");
    if (model == ZC_CPP_LDOUBLE_EXT80 || model == ZC_CPP_LDOUBLE_BINARY128) {
        /* Builtin spelling, public spelling, ext80 value, binary128 value. */
        static const char *const limits[][4] = {
            {"__LDBL_MANT_DIG__", "LDBL_MANT_DIG", "64", "113"},
            {"__LDBL_DIG__", "LDBL_DIG", "18", "33"},
            {"__LDBL_DECIMAL_DIG__", "LDBL_DECIMAL_DIG", "21", "36"},
            {"__LDBL_MAX_EXP__", "LDBL_MAX_EXP", "16384", "16384"},
            {"__LDBL_MIN_EXP__", "LDBL_MIN_EXP", "(-16381)", "(-16381)"},
            {"__LDBL_MAX_10_EXP__", "LDBL_MAX_10_EXP", "4932", "4932"},
            {"__LDBL_MIN_10_EXP__", "LDBL_MIN_10_EXP", "(-4931)", "(-4931)"},
            {"__LDBL_MAX__", "LDBL_MAX", "0x1.fffffffffffffffep+16383L", "0x1.ffffffffffffffffffffffffffffp+16383L"},
            {"__LDBL_MIN__", "LDBL_MIN", "0x1p-16382L", "0x1p-16382L"},
            {"__LDBL_EPSILON__", "LDBL_EPSILON", "0x1p-63L", "0x1p-112L"},
            {"__LDBL_DENORM_MIN__", "LDBL_TRUE_MIN", "0x1p-16445L", "0x1p-16494L"},
            {"__DECIMAL_DIG__", "DECIMAL_DIG", "21", "36"},
        };
        size_t column = model == ZC_CPP_LDOUBLE_BINARY128 ? 3 : 2;
        for (size_t i = 0; i < sizeof limits / sizeof limits[0]; i++) {
            zero_cc_cpp_define_obj(cpp, limits[i][0], limits[i][column]);
            zero_cc_cpp_define_obj(cpp, limits[i][1], limits[i][column]);
        }
    }
    /* Atomic memory orders */
    zero_cc_cpp_define_obj(cpp, "__ATOMIC_SEQ_CST", "5");
    zero_cc_cpp_define_obj(cpp, "__ATOMIC_RELAXED", "0");
    zero_cc_cpp_define_obj(cpp, "__ATOMIC_CONSUME", "1");
    zero_cc_cpp_define_obj(cpp, "__ATOMIC_ACQUIRE", "2");
    zero_cc_cpp_define_obj(cpp, "__ATOMIC_RELEASE", "3");
    zero_cc_cpp_define_obj(cpp, "__ATOMIC_ACQ_REL", "4");
    zero_cc_cpp_define_func1_var(cpp, "va_start", "ap", "__builtin_va_start(ap, ##__VA_ARGS__)");
    zero_cc_cpp_define_func2(cpp, "__builtin_va_arg", "ap", "type", "__builtin_va_arg(ap, type)");
    zero_cc_cpp_define_func1(cpp, "__builtin_va_end", "ap", "((void)0)");
    zero_cc_cpp_define_func2(cpp, "__builtin_va_copy", "dest", "src", "((void)((dest) = (src)))");
    zero_cc_cpp_define_func2(cpp, "__va_copy", "dest", "src", "((void)((dest) = (src)))");
    zero_cc_cpp_define_func2(cpp, "va_arg", "ap", "type", "__builtin_va_arg(ap, type)");
    zero_cc_cpp_define_func1(cpp, "va_end", "ap", "((void)0)");
    zero_cc_cpp_define_func2(cpp, "va_copy", "dest", "src", "((void)((dest) = (src)))");
    zero_cc_cpp_define_func1(cpp, "__attribute__", "x", "");
    zero_cc_cpp_define_func1(cpp, "__attribute", "x", "");
    zero_cc_cpp_define_func1(cpp, "__declspec", "x", "");
    zero_cc_cpp_define_func1(cpp, "_declspec", "x", "");
    zero_cc_cpp_define_obj(cpp, "__extension__", "");
    zero_cc_cpp_define_obj(cpp, "__restrict", "restrict");
    zero_cc_cpp_define_obj(cpp, "__restrict__", "restrict");
    zero_cc_cpp_define_obj(cpp, "__inline__", "inline");
    zero_cc_cpp_define_obj(cpp, "__inline", "inline");
    zero_cc_cpp_define_obj(cpp, "__volatile__", "volatile");
    zero_cc_cpp_define_obj(cpp, "__volatile", "volatile");
    zero_cc_cpp_define_obj(cpp, "__const", "const");
    zero_cc_cpp_define_obj(cpp, "__const__", "const");
#if defined(ZERO_CC_TARGET_X86_64)
    zero_cc_cpp_define_obj(cpp, "__x86_64__", "1");
    zero_cc_cpp_define_obj(cpp, "__LP64__", "1");
#elif defined(ZERO_CC_TARGET_ARM64)
    zero_cc_cpp_define_obj(cpp, "__aarch64__", "1");
    zero_cc_cpp_define_obj(cpp, "__LP64__", "1");
#endif
    zero_cc_cpp_define_obj(cpp, "__ORDER_LITTLE_ENDIAN__", "1234");
    zero_cc_cpp_define_obj(cpp, "__ORDER_BIG_ENDIAN__", "4321");
    zero_cc_cpp_define_obj(cpp, "__ORDER_PDP_ENDIAN__", "3412");
    zero_cc_cpp_define_obj(cpp, "__BYTE_ORDER__", "1234");
    zero_cc_cpp_define_obj(cpp, "__FLOAT_WORD_ORDER__", "1234");
    zero_cc_cpp_define_obj(cpp, "__SIZE_TYPE__", "unsigned long");
    zero_cc_cpp_define_obj(cpp, "__PTRDIFF_TYPE__", "long");
    zero_cc_cpp_define_obj(cpp, "__INTPTR_TYPE__", "long");
    zero_cc_cpp_define_obj(cpp, "__UINTPTR_TYPE__", "unsigned long");
    zero_cc_cpp_define_obj(cpp, "__INTMAX_TYPE__", "long");
    zero_cc_cpp_define_obj(cpp, "__UINTMAX_TYPE__", "unsigned long");
    zero_cc_cpp_define_obj(cpp, "__WCHAR_TYPE__", "int");
    zero_cc_cpp_define_obj(cpp, "__WCHAR_WIDTH__", "32");
    zero_cc_cpp_define_obj(cpp, "__SIZEOF_WCHAR_T__", "4");
    zero_cc_cpp_define_obj(cpp, "__WCHAR_MAX__", "2147483647");
    zero_cc_cpp_define_obj(cpp, "__WCHAR_MIN__", "(-2147483647 - 1)");
    zero_cc_cpp_define_obj(cpp, "__WINT_TYPE__", "unsigned int");
    zero_cc_cpp_define_obj(cpp, "__WINT_WIDTH__", "32");
    zero_cc_cpp_define_obj(cpp, "__SIZEOF_WINT_T__", "4");
    zero_cc_cpp_define_obj(cpp, "__INT8_TYPE__", "signed char");
    zero_cc_cpp_define_obj(cpp, "__INT16_TYPE__", "short");
    zero_cc_cpp_define_obj(cpp, "__INT32_TYPE__", "int");
    zero_cc_cpp_define_obj(cpp, "__INT64_TYPE__", "long");
    zero_cc_cpp_define_obj(cpp, "__UINT8_TYPE__", "unsigned char");
    zero_cc_cpp_define_obj(cpp, "__UINT16_TYPE__", "unsigned short");
    zero_cc_cpp_define_obj(cpp, "__UINT32_TYPE__", "unsigned int");
    zero_cc_cpp_define_obj(cpp, "__UINT64_TYPE__", "unsigned long");
}

/* GCC defines -D'NAME[(params)][=value]' as the directive
 * `#define NAME[(params)] value`, with value 1 when there is no '=' and
 * anything after a newline dropped. A parameter list therefore goes through
 * the directive parser. A later -D replaces an earlier one of either kind. */
void zero_cc_cpp_define_cmdline(ZeroCCPreprocessor *cpp, const char *name, const char *value) {
    if (!value) value = "1";
    size_t id_len = 0;
    while (name[id_len] && name[id_len] != '(') id_len++;
    char id[128];
    snprintf(id, sizeof(id), "%.*s", (int)id_len, name);
    const ZeroCCMacro *old = zero_cc_cpp_find_macro(cpp, id);
    bool function_like = name[id_len] == '(';
    if (old && (function_like || old->param_count >= 0)) zero_cc_cpp_undefine(cpp, id);
    int value_len = (int)strcspn(value, "\n");
    if (!function_like) {
        char *text = strndup(value, (size_t)value_len);
        zero_cc_cpp_define_obj(cpp, name, text);
        free(text);
        return;
    }
    ZeroCCBuffer line, unused;
    zero_cc_buf_init(&line, strlen(name) + (size_t)value_len + 16);
    zero_cc_buf_init(&unused, 16);
    zero_cc_buf_puts(&line, "#define ");
    zero_cc_buf_puts(&line, name);
    zero_cc_buf_putc(&line, ' ');
    for (int i = 0; i < value_len; i++) zero_cc_buf_putc(&line, value[i]);
    zero_cc_buf_putc(&line, '\n');
    zero_cc_buf_putc(&line, 0);
    int saved_line = cpp->line_num;
    zero_cc_cpp_process_text(cpp, line.data, &unused);
    cpp->line_num = saved_line;
    zero_cc_buf_free(&line);
    zero_cc_buf_free(&unused);
}

/* GCC's x86-64 values. __STDC_IEC_60559_DFP__ stays undefined: it also
 * promises library support (conversions, formatting) we do not have. */
void zero_cc_cpp_define_decimal_macros(ZeroCCPreprocessor *cpp, const ZeroCCDefines *defines) {
    if (defines ? defines->no_dfp
                : !zero_cc_get_target_traits(zero_cc_get_native_backend()->isa)->has_dfp)
        return;
    static const char *const limits[][2] = {
        {"__DECIMAL_BID_FORMAT__", "1"},
        {"__DEC_EVAL_METHOD__", "2"},
        {"__DEC32_MANT_DIG__", "7"},
        {"__DEC32_MIN_EXP__", "(-94)"},
        {"__DEC32_MAX_EXP__", "97"},
        {"__DEC32_MIN__", "1E-95DF"},
        {"__DEC32_MAX__", "9.999999E96DF"},
        {"__DEC32_EPSILON__", "1E-6DF"},
        {"__DEC32_SUBNORMAL_MIN__", "0.000001E-95DF"},
        {"__DEC64_MANT_DIG__", "16"},
        {"__DEC64_MIN_EXP__", "(-382)"},
        {"__DEC64_MAX_EXP__", "385"},
        {"__DEC64_MIN__", "1E-383DD"},
        {"__DEC64_MAX__", "9.999999999999999E384DD"},
        {"__DEC64_EPSILON__", "1E-15DD"},
        {"__DEC64_SUBNORMAL_MIN__", "0.000000000000001E-383DD"},
        {"__DEC128_MANT_DIG__", "34"},
        {"__DEC128_MIN_EXP__", "(-6142)"},
        {"__DEC128_MAX_EXP__", "6145"},
        {"__DEC128_MIN__", "1E-6143DL"},
        {"__DEC128_MAX__", "9.999999999999999999999999999999999E6144DL"},
        {"__DEC128_EPSILON__", "1E-33DL"},
        {"__DEC128_SUBNORMAL_MIN__", "0.000000000000000000000000000000001E-6143DL"},
    };
    for (size_t i = 0; i < sizeof limits / sizeof limits[0]; i++)
        zero_cc_cpp_define_obj(cpp, limits[i][0], limits[i][1]);
}
