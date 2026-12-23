#ifndef ZERO_CC_KEYWORDS_INC
#define ZERO_CC_KEYWORDS_INC

/* C99, C11, and C23 keywords table */
typedef struct {
    const char *name;
    ZeroCCTokType type;
} KeywordEntry;

static const KeywordEntry keyword_table[] = {
    {"auto",           TK_AUTO},
    {"__auto_type",    TK_GNU_AUTO_TYPE},
    {"break",          TK_BREAK},
    {"case",           TK_CASE},
    {"char",           TK_CHAR},
    {"const",          TK_CONST},
    {"continue",       TK_CONTINUE},
    {"default",        TK_DEFAULT},
    {"do",             TK_DO},
    {"double",         TK_DOUBLE_KW},
    {"else",           TK_ELSE},
    {"enum",           TK_ENUM},
    {"extern",         TK_EXTERN},
    {"float",          TK_FLOAT_KW},
    {"for",            TK_FOR},
    {"goto",           TK_GOTO},
    {"if",             TK_IF},
    {"inline",         TK_INLINE},
    {"int",            TK_INT},
    {"long",           TK_LONG},
    {"register",       TK_REGISTER},
    {"restrict",       TK_RESTRICT},
    {"return",         TK_RETURN},
    {"short",          TK_SHORT},
    {"signed",         TK_SIGNED},
    {"__signed",       TK_SIGNED},
    {"__signed__",     TK_SIGNED},
    {"sizeof",         TK_SIZEOF},
    {"static",         TK_STATIC},
    {"struct",         TK_STRUCT},
    {"switch",         TK_SWITCH},
    {"typedef",        TK_TYPEDEF},
    {"union",          TK_UNION},
    {"unsigned",       TK_UNSIGNED},
    {"void",           TK_VOID},
    {"volatile",       TK_VOLATILE},
    {"while",          TK_WHILE},

    /* C99 / C11 / C23 builtins and keywords */
    {"_Alignas",       TK_ALIGNAS},
    {"_Alignof",       TK_ALIGNOF},
    {"_Atomic",        TK_ATOMIC},
    {"_Bool",          TK_BOOL_KW},
    {"_Generic",       TK_GENERIC},
    {"_Noreturn",      TK_NORETURN},
    {"_Static_assert", TK_STATIC_ASSERT},
    {"_Thread_local",  TK_THREAD_LOCAL},
    {"__thread",       TK_THREAD_LOCAL},

    /* C23 keywords */
    {"alignas",        TK_ALIGNAS},
    {"alignof",        TK_ALIGNOF},
    {"__alignof",      TK_ALIGNOF},
    {"__alignof__",    TK_ALIGNOF},
    {"__builtin_alignof", TK_ALIGNOF},
    {"__label__",      TK_LABEL},
    {"constexpr",      TK_CONSTEXPR},
    {"nullptr",        TK_NULLPTR},
    {"static_assert",  TK_STATIC_ASSERT},
    {"thread_local",   TK_THREAD_LOCAL},
    {"typeof",         TK_TYPEOF},
    {"typeof_unqual",  TK_TYPEOF_UNQUAL},
    {"__typeof",       TK_TYPEOF},
    {"__typeof__",     TK_TYPEOF},
    {"__typeof_unqual", TK_TYPEOF_UNQUAL},
    {"__typeof_unqual__", TK_TYPEOF_UNQUAL},
    /* C23 6.4.4.1: true/false are keywords only in c23/gnu23 mode.
     * In other dialects they are lexed as TK_TRUE/TK_FALSE here but
     * reverted to TK_IDENT by zero_cc_tokenize_c99 when not in C23
     * mode (so `loop-9.c` under -std=gnu17 with `int false()` keeps
     * working, and <stdbool.h> macro expansion is unaffected since the
     * preprocessor works on text, not tokens). */
    {"true",           TK_TRUE},
    {"false",          TK_FALSE},
};

#define KEYWORD_COUNT (sizeof(keyword_table) / sizeof(keyword_table[0]))

#endif /* ZERO_CC_KEYWORDS_INC */
