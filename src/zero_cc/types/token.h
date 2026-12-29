#ifndef ZERO_CC_TYPES_TOKEN_H
#define ZERO_CC_TYPES_TOKEN_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
/* Forward declarations for backend structs – needed because zero_cc_backends.h
   refers to them before they are defined. */
typedef struct ZeroCCEmitBackend   ZeroCCEmitBackend;
typedef struct ZeroCCLinkBackend   ZeroCCLinkBackend;
typedef struct ZeroCCMemoryBackend ZeroCCMemoryBackend;
typedef struct ZeroCCABICallBackend ZeroCCABICallBackend;
typedef struct ZeroCCAtomicBackend ZeroCCAtomicBackend;
typedef struct ZeroCCGenericBackend ZeroCCGenericBackend;
typedef struct ZeroCCStdlibBackend ZeroCCStdlibBackend;
typedef struct ZeroCCDiagBackend   ZeroCCDiagBackend;
#include "zero_cc/jit/backends.h"

typedef enum {
    TK_EOF = 0,
    TK_NUM, TK_STRING, TK_IDENT,
    /* Keywords */
    TK_INT, TK_CHAR, TK_VOID, TK_STRUCT, TK_UNION, TK_TYPEDEF, TK_RETURN,
    TK_IF, TK_ELSE, TK_WHILE, TK_FOR, TK_DO, TK_BREAK, TK_CONTINUE,
    TK_SIZEOF, TK_STATIC, TK_INLINE,
    TK_ENUM, TK_SWITCH, TK_CASE, TK_DEFAULT,
    TK_FLOAT_KW, TK_DOUBLE_KW, TK_BOOL_KW, TK_SIGNED, TK_UNSIGNED, TK_SHORT, TK_LONG,
    TK_AUTO, TK_GENERIC, TK_NULLPTR, TK_TRUE, TK_FALSE,
    TK_STATIC_ASSERT, TK_ALIGNAS, TK_ALIGNOF, TK_LABEL,
    TK_NORETURN, TK_THREAD_LOCAL, TK_ATOMIC,
    TK_TYPEOF, TK_TYPEOF_UNQUAL,
    /* Missing C keywords */
    TK_CONST, TK_EXTERN, TK_REGISTER, TK_RESTRICT, TK_VOLATILE, TK_GOTO,
    TK_CONSTEXPR,
    /* Operators & Punctuation */
    TK_SEMI, TK_COLON, TK_QUESTION, TK_LBRACE, TK_RBRACE, TK_LPAREN, TK_RPAREN, TK_LBRACKET, TK_RBRACKET,
    TK_COMMA, TK_ASSIGN, TK_PLUS, TK_MINUS, TK_STAR, TK_SLASH, TK_PERCENT,
    TK_AMP, TK_PIPE, TK_CARET, TK_TILDE, TK_BANG,
    TK_EQ, TK_NE, TK_LT, TK_LE, TK_GT, TK_GE,
    TK_LOGAND, TK_LOGOR, TK_SHL, TK_SHR,
    TK_ARROW, TK_DOT,
    TK_HASH, TK_PASTE,
    TK_ELLIPSIS,
    TK_FLOAT, TK_CHAR_LIT,
    TK_INC, TK_DEC,
    /* Compound assignment operators */
    TK_ADD_ASSIGN, TK_SUB_ASSIGN, TK_MUL_ASSIGN, TK_DIV_ASSIGN,
    TK_MOD_ASSIGN, TK_AND_ASSIGN, TK_OR_ASSIGN, TK_XOR_ASSIGN, TK_SHL_ASSIGN, TK_SHR_ASSIGN,
    /* C23 double colon and attribute double brackets */
    TK_COLONCOLON, TK_LDBRACKET, TK_RDBRACKET, TK_GNU_AUTO_TYPE
} ZeroCCTokType;

typedef struct ZeroCCToken {
    ZeroCCTokType type;
    int64_t num_val;
    double float_val;
    /* TK_FLOAT with a quad suffix (Q / f128 / f64x): the literal's
     * correctly-rounded binary128 pattern, computed by the lexer
     * while the text is at hand (the token's src pointer is not
     * stable across the full tokenization). Zero otherwise. */
    uint64_t quad_lo;
    uint64_t quad_hi;
    /* TK_FLOAT with a decimal suffix (df/dd/dl): the literal's BID
     * pattern, computed by the lexer like the quad pattern above.
     * dec_width is 0 (not decimal) or 32/64/128; the pattern lives in
     * dec_lo (32/64-bit) or dec_lo/dec_hi (128-bit). */
    /* Decimal suffixes and the x87 form of an L-suffixed literal
     * are disjoint. Share space; L also retains its binary128 bits. */
    union { uint64_t dec_lo; uint64_t ext80_sig; };
    union { uint64_t dec_hi; uint64_t ext80_sign_exp; };
    uint8_t dec_width;
    uint8_t int_suffix; /* bitflags: 1=U, 2=L, 4=LL, 8=complex, 16=WB (C23) */
    bool int_nondecimal; /* integer constant written in hex, octal or binary */
    uint8_t is_wide;    /* 1 for wide character/string literals (L'x', L"str") */
    uint8_t is_utf16;   /* u-prefixed string, encoded as two-byte code units */
    char str_val[128];
    char *allocated_str; /* for long strings (> 127 chars) */
    size_t str_len;      /* string-literal content length in bytes (excl. NUL); 0 = use strlen */
    const char *filename; /* source filename if available */
    size_t line;      /* 1-based line number */
    size_t col;       /* 1-based column number */
    const char *src;   /* pointer into original source */
    size_t len;        /* length of token in source */
} ZeroCCToken;

typedef ZeroCCToken ZeroCCTokenV2;

static inline size_t zc_token_string_width(const ZeroCCToken *t) {
    return t->is_utf16 ? 2 : t->is_wide ? 4 : 1;
}

/* True byte length of a TK_STRING token's content.  String literals may
 * contain embedded NUL bytes (\0, \000, raw 0x00 ...), where strlen() on
 * str_val/allocated_str stops early and under-sizes char arrays, rodata
 * emission, and initializer copies.  The lexer records the full content
 * length in str_len; fall back to strlen() for synthetic tokens that never
 * went through zero_cc_scan_string. */
static inline size_t zero_cc_token_str_len(const ZeroCCToken *t) {
    if (t->str_len > 0) return t->str_len;
    const char *s = (t->allocated_str) ? t->allocated_str : t->str_val;
    return strlen(s);
}

/* Type System */

#endif /* ZERO_CC_TYPES_TOKEN_H */
