/* Token Scanning Functions */
#ifndef ZERO_CC_LEXER_SCAN_H
#define ZERO_CC_LEXER_SCAN_H

#include <stdbool.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include "zero_cc/lexer/state.h"
#include "zero_cc/types/token.h"
#include "zero_cc/parser/quad_literal.h"
#include "zero_cc/parser/decimal_literal.h"

/* Forward declarations for scan functions */
static int zero_cc_scan_number(ZeroCCLexer *lx, ZeroCCToken *tok);
static int zero_cc_scan_string(ZeroCCLexer *lx, ZeroCCToken *tok);
static bool zc_string_sequence_is_utf16(const char *s);
static int zero_cc_scan_char(ZeroCCLexer *lx, ZeroCCToken *tok);
static int zero_cc_scan_identifier(ZeroCCLexer *lx, ZeroCCToken *tok);
static int zero_cc_scan_operator(ZeroCCLexer *lx, ZeroCCToken *tok);
static int zero_cc_handle_escape(const char **s, size_t *offset, char *out_str, int *out_val);

#include "zero_cc/lexer/init.h"
#include "zero_cc/lexer/tokenize.h"

/* Handle escape sequences */
static int zero_cc_handle_escape(const char **s, size_t *offset, char *out_str, int *out_val) {
    if (!s || !*s || !**s) return 0;

    char esc = **s;
    int val = 0;
    int handled = 1;

    switch (esc) {
        case 'a': val = '\a'; break;
        case 'b': val = '\b'; break;
        case 'f': val = '\f'; break;
        case 'n': val = '\n'; break;
        case 'r': val = '\r'; break;
        case 't': val = '\t'; break;
        case 'v': val = '\v'; break;
        case '\\': val = '\\'; break;
        case '\'': val = '\''; break;
        case '"': val = '"'; break;
        case '?': val = '?'; break;
        case 'e': case 'E': val = 0x1B; break; /* GNU escape: \e */
        case 'u': {
            /* \uXXXX */
            const char *p = *s + 1;
            int hex = 0, digits = 0;
            while (digits < 4 && isxdigit((unsigned char)*p)) {
                char c = *p++;
                hex = hex * 16 + (isdigit(c) ? c - '0' : (tolower(c) - 'a' + 10));
                digits++;
            }
            if (digits == 4) {
                val = hex;
                if (offset) *offset += digits;
                *s = p - 1;
            } else {
                handled = 0;
                val = (unsigned char)'u';
            }
            break;
        }
        case 'U': {
            /* \UXXXXXXXX */
            const char *p = *s + 1;
            int hex = 0, digits = 0;
            while (digits < 8 && isxdigit((unsigned char)*p)) {
                char c = *p++;
                hex = hex * 16 + (isdigit(c) ? c - '0' : (tolower(c) - 'a' + 10));
                digits++;
            }
            if (digits == 8) {
                val = hex;
                if (offset) *offset += digits;
                *s = p - 1;
            } else {
                handled = 0;
                val = (unsigned char)'U';
            }
            break;
        }
        case 'x': {
            /* Hex escape: \x... (longest sequence of hex digits) */
            const char *p = *s + 1;
            uint64_t hex = 0;
            int digits = 0;
            while (isxdigit((unsigned char)*p)) {
                char c = *p++;
                hex = (hex << 4) | (isdigit((unsigned char)c) ? c - '0' : (tolower((unsigned char)c) - 'a' + 10));
                digits++;
            }
            if (digits == 0) {
                handled = 0;
                val = (unsigned char)'x';
            } else {
                val = (int)hex;
                if (offset) *offset += digits;
                *s = p - 1;
            }
            break;
        }
        default:
            /* Octal escape: \ooo (up to 3 octal digits) */
            if (esc >= '0' && esc <= '7') {
                int oct = 0;
                int digits = 0;
                const char *p = *s;
                while (digits < 3 && *p >= '0' && *p <= '7') {
                    oct = oct * 8 + (*p - '0');
                    p++; digits++;
                }
                val = oct;
                if (offset) *offset += (digits - 1);
                *s = p - 1;
            } else {
                handled = 0;
                val = (unsigned char)esc;
            }
            break;
    }

    if (out_val) *out_val = val;
    if (out_str && handled) *out_str = (char)val;
    return handled;
}

/* Scan a character literal */
static int zero_cc_scan_char(ZeroCCLexer *lx, ZeroCCToken *tok) {
    const char *start = lx->cur;
    size_t line = lx->line;
    size_t col = lx->col;
    size_t offset = lx->offset;

    const char *s = lx->cur;
    s++; offset++; col++;  /* skip opening ' */

    if (!*s) {
        tok->type = TK_EOF;
        return -1;
    }

    int val = 0;
    while (*s && *s != '\'' && *s != '\n') {
        int ch = 0;
        if (*s == '\\') {
            s++; offset++; col++;
            if (!*s) {
                tok->type = TK_EOF;
                return -1;
            }
            const char *esc_start = s;
            if (!zero_cc_handle_escape(&s, &offset, NULL, &ch)) {
                ch = (unsigned char)*s;
            }
            col += (s - esc_start);
            s++; offset++; col++;
        } else if (tok->is_wide && (unsigned char)*s >= 0x80) {
            unsigned char c0 = (unsigned char)*s;
            if ((c0 & 0xE0) == 0xC0 && (unsigned char)s[1] >= 0x80) {
                ch = ((c0 & 0x1F) << 6) | ((unsigned char)s[1] & 0x3F);
                s += 2; offset += 2; col += 2;
            } else if ((c0 & 0xF0) == 0xE0 && (unsigned char)s[1] >= 0x80 && (unsigned char)s[2] >= 0x80) {
                ch = ((c0 & 0x0F) << 12) | (((unsigned char)s[1] & 0x3F) << 6) | ((unsigned char)s[2] & 0x3F);
                s += 3; offset += 3; col += 3;
            } else if ((c0 & 0xF8) == 0xF0 && (unsigned char)s[1] >= 0x80 && (unsigned char)s[2] >= 0x80 && (unsigned char)s[3] >= 0x80) {
                ch = ((c0 & 0x07) << 18) | (((unsigned char)s[1] & 0x3F) << 12) | (((unsigned char)s[2] & 0x3F) << 6) | ((unsigned char)s[3] & 0x3F);
                s += 4; offset += 4; col += 4;
            } else {
                ch = c0;
                s++; offset++; col++;
            }
        } else {
            ch = (unsigned char)*s;
            s++; offset++; col++;
        }
        val = tok->is_wide ? ch : ((val << 8) | (ch & 0xFF));
    }

    if (*s == '\'') {
        s++; offset++; col++;
    } else {
        /* Unterminated character literal - continue anyway */
    }

    tok->type = TK_CHAR_LIT;
    tok->num_val = (int64_t)val;
    tok->len = s - start;
    tok->line = line;
    tok->col = col;

    lx->cur = s;
    lx->line = line;
    lx->col = col;
    lx->offset = offset;
    return 0;
}

/* A sequence of ordinary string tokens adopts the u prefix of an adjacent
 * UTF-16 token. Inspect the spelling before decoding any of the ordinary
 * pieces, so UCNs in those pieces keep their full code point. */
static bool zc_string_sequence_is_utf16(const char *s) {
    while (*s == '"') {
        s++;
        for (;;) {
            s = strpbrk(s, "\\\"");
            if (!s) return false;
            if (*s++ != '\\') break;
            if (!*s) return false;
            s++;
        }
        while (*s && isspace((unsigned char)*s)) s++;
        if (s[0] == 'u' && s[1] == '"') return true;
    }
    return false;
}

/* Scan a string literal */
static int zero_cc_scan_string(ZeroCCLexer *lx, ZeroCCToken *tok) {
    const char *start = lx->cur;
    size_t line = lx->line;
    size_t col = lx->col;
    size_t offset = lx->offset;

    size_t sl = 0;
    size_t cap = sizeof(tok->str_val);
    char *buf = tok->str_val;
    tok->type = TK_STRING;
    tok->allocated_str = NULL;
    size_t width = zc_token_string_width(tok);

    const char *s = lx->cur;

    while (*s == '"') {
        s++; offset++; col++;  /* skip opening " */
        while (*s && *s != '"') {
            int char_val = 0;
            bool numeric_escape = false;
            if (*s == '\\' && s[1]) {
                s++; offset++; col++;
                char esc = *s;
                const char *esc_start = s;
                numeric_escape = esc == 'x' || (esc >= '0' && esc <= '7');
                if (!zero_cc_handle_escape(&s, &offset, NULL, &char_val)) {
                    char_val = (unsigned char)esc;
                }
                col += (size_t)(s - esc_start);
                s++; offset++; col++;
            } else if (width > 1 && (unsigned char)*s >= 0x80) {
                unsigned char c0 = (unsigned char)*s;
                if ((c0 & 0xE0) == 0xC0 && (unsigned char)s[1] >= 0x80) {
                    char_val = ((c0 & 0x1F) << 6) | ((unsigned char)s[1] & 0x3F);
                    s += 2; offset += 2; col += 2;
                } else if ((c0 & 0xF0) == 0xE0 && (unsigned char)s[1] >= 0x80 && (unsigned char)s[2] >= 0x80) {
                    char_val = ((c0 & 0x0F) << 12) | (((unsigned char)s[1] & 0x3F) << 6) | ((unsigned char)s[2] & 0x3F);
                    s += 3; offset += 3; col += 3;
                } else if ((c0 & 0xF8) == 0xF0 && (unsigned char)s[1] >= 0x80 && (unsigned char)s[2] >= 0x80 && (unsigned char)s[3] >= 0x80) {
                    char_val = ((c0 & 0x07) << 18) | (((unsigned char)s[1] & 0x3F) << 12) | (((unsigned char)s[2] & 0x3F) << 6) | ((unsigned char)s[3] & 0x3F);
                    s += 4; offset += 4; col += 4;
                } else {
                    char_val = c0;
                    s++; offset++; col++;
                }
            } else {
                char_val = (unsigned char)*s;
                if (*s == '\n') { line++; col = 1; }
                else col++;
                s++; offset++;
            }

            /* Append char, resizing dynamically if needed */
            uint32_t code = (uint32_t)char_val;
            bool pair = width == 2 && !numeric_escape && code >= 0x10000 && code <= 0x10ffff;
            size_t bytes_needed = (pair ? 4 : width) + width;
            while (sl + bytes_needed >= cap) {
                if (buf == tok->str_val) {
                    buf = (char *)malloc(256);
                    if (buf) {
                        cap = 256;
                        memcpy(buf, tok->str_val, sl);
                        tok->allocated_str = buf;
                    } else {
                        buf = tok->str_val; /* fallback */
                        break;
                    }
                } else {
                    cap *= 2;
                    char *new_buf = (char *)realloc(buf, cap);
                    if (new_buf) {
                        buf = new_buf;
                        tok->allocated_str = buf;
                    } else {
                        break;
                    }
                }
            }
            if (sl + bytes_needed > cap) break;
            if (pair) {
                uint32_t payload = code - 0x10000;
                uint16_t hi = (uint16_t)(0xd800 + (payload >> 10));
                uint16_t lo = (uint16_t)(0xdc00 + (payload & 0x3ff));
                buf[sl++] = (char)(hi & 0xff);
                buf[sl++] = (char)(hi >> 8);
                code = lo;
            }
            for (size_t i = 0; i < width; i++) buf[sl++] = (char)(code >> (8 * i));
        }
        if (*s == '"') {
            s++; offset++; col++;  /* skip closing " */
        }
        /* Skip whitespace between string literals (concatenation) */
        while (*s && isspace((unsigned char)*s)) {
            if (*s == '\n') { line++; col = 1; }
            else col++;
            s++; offset++;
        }
        if (tok->is_utf16 && s[0] == 'u' && s[1] == '"') {
            s++; offset++; col++;
        }
    }

    memset(buf + sl, 0, width);
    tok->str_len = sl;
    if (buf != tok->str_val) {
        /* Keep first 127 bytes in str_val for compatibility with functions accessing str_val directly */
        memcpy(tok->str_val, buf, sizeof(tok->str_val) - 1);
        tok->str_val[sizeof(tok->str_val) - 1] = '\0';
    }
    tok->len = s - start;
    tok->line = line;
    tok->col = col;

    lx->cur = s;
    lx->line = line;
    lx->col = col;
    lx->offset = offset;
    return 0;
}

/* Scan a numeric literal (integer or floating point) */
static int zero_cc_scan_number(ZeroCCLexer *lx, ZeroCCToken *tok) {
    const char *start = lx->cur;
    size_t line = lx->line;
    size_t col = lx->col;
    size_t offset = lx->offset;

    const char *s = lx->cur;

    /* Check for binary integer literals: 0b... or 0B... */
    if (s[0] == '0' && (s[1] == 'b' || s[1] == 'B') && (s[2] == '0' || s[2] == '1')) {
        s += 2; offset += 2; col += 2;
        unsigned long long bval = 0;
        while (*s == '0' || *s == '1' || *s == '\'') {
            if (*s == '\'') {
                s++; offset++; col++;
                continue;
            }
            bval = (bval << 1) | (*s - '0');
            s++; offset++; col++;
        }
        tok->type = TK_NUM;
        tok->num_val = (int64_t)bval;

        /* Parse integer suffixes */
        uint8_t suf = 0;
        while (*s) {
            if (*s == 'u' || *s == 'U') {
                suf |= 1;
                s++; offset++; col++;
            } else if ((*s == 'l' || *s == 'L') && (s[1] == 'l' || s[1] == 'L')) {
                suf |= 4;
                s += 2; offset += 2; col += 2;
            } else if (*s == 'l' || *s == 'L') {
                suf |= 2;
                s++; offset++; col++;
            } else if ((*s == 'w' || *s == 'W') && (s[1] == 'b' || s[1] == 'B')) {
                suf |= 16;
                s += 2; offset += 2; col += 2;
            } else {
                break;
            }
        }
        tok->int_suffix = suf;
        tok->len = s - start;
        tok->line = line;
        tok->col = col;
        lx->cur = s; lx->line = line; lx->col = col; lx->offset = offset;
        return 0;
    }

    /* Check if the literal contains digit separators (') */
    char clean_buf[128];
    const char *parse_str = s;
    const char *scan_ptr = s;
    bool has_sep = false;

    /* Peek ahead across the numeric literal to check for digit separators */
    bool is_hex = (scan_ptr[0] == '0' && (scan_ptr[1] == 'x' || scan_ptr[1] == 'X'));
    if (is_hex) scan_ptr += 2;
    while (*scan_ptr && (isxdigit((unsigned char)*scan_ptr) || *scan_ptr == '.' ||
           *scan_ptr == 'e' || *scan_ptr == 'E' || *scan_ptr == 'p' || *scan_ptr == 'P' ||
           *scan_ptr == '+' || *scan_ptr == '-' || *scan_ptr == '\'' ||
           *scan_ptr == 'i' || *scan_ptr == 'I' || *scan_ptr == 'f' || *scan_ptr == 'F' ||
           *scan_ptr == 'l' || *scan_ptr == 'L')) {
        if (*scan_ptr == '\'') {
            has_sep = true;
        }
        scan_ptr++;
    }

    if (has_sep) {
        size_t c_idx = 0;
        const char *p = s;
        while (p < scan_ptr && c_idx < sizeof(clean_buf) - 1) {
            if (*p != '\'') {
                clean_buf[c_idx++] = *p;
            }
            p++;
        }
        clean_buf[c_idx] = '\0';
        parse_str = clean_buf;
    }

    /* Try parsing as floating-point first if it contains '.', 'e'/'E', or hex-float exponent 'p'/'P' */
    char *endptr_d = NULL;
    double dv = strtod(parse_str, &endptr_d);

    bool has_fp = false;
    if (endptr_d && endptr_d != parse_str) {
        /* Hex literals: 'e'/'E' are ordinary hex DIGITS, not exponent
         * markers.  Per C99 6.4.4.2 a hex literal is a floating
         * constant only when it has a '.' or a p/P exponent; `0x123456789ABCDEFLL`
         * is a long long, not a hex float.  The pre-fix naive scan saw
         * the 'E' digit and took the float path, consuming one 'L' as a
         * long-double suffix and leaving the second 'L' dangling (parse
         * error) or storing a double in an int. */
        bool is_hex_lit = (parse_str[0] == '0' &&
                           (parse_str[1] == 'x' || parse_str[1] == 'X'));
        for (char *q = (char*)parse_str; q < endptr_d; q++) {
            if (*q == '.') {
                has_fp = true;
                break;
            }
            if ((is_hex_lit && (*q == 'p' || *q == 'P')) ||
                (!is_hex_lit && (*q == 'e' || *q == 'E'))) {
                has_fp = true;
                break;
            }
        }
    }

    /* C23 decimal suffix on a bare digit run (1dd, 2e3dl): a floating
     * constant even without '.' or an exponent. */
    if (!has_fp && endptr_d && endptr_d != parse_str &&
        (endptr_d[0] == 'd' || endptr_d[0] == 'D') &&
        (endptr_d[1] == 'f' || endptr_d[1] == 'F' || endptr_d[1] == 'd' ||
         endptr_d[1] == 'D' || endptr_d[1] == 'l' || endptr_d[1] == 'L'))
        has_fp = true;

    if (has_fp) {
        /* Floating point */
        tok->type = TK_FLOAT;
        tok->float_val = dv;
        size_t consumed_clean = endptr_d - parse_str;
        /* Advance in original source skipping matching characters / separators */
        size_t matched = 0;
        while (*s && matched < consumed_clean) {
            if (*s == '\'') {
                s++; offset++; col++;
                continue;
            }
            matched++;
            s++; offset++; col++;
        }

        /* Suffixes (C99 6.14.2.2 / GCC): i/I (imaginary, bit3) may combine
         * with f/F (float, bit0) or l/L (long double, bit1) in EITHER order
         * - GCC accepts `1.0iF`, `1.0fi`, `1.0li`, etc.  A leading or
         * trailing i/I marks an imaginary literal (value is the IMAGINARY
         * part).  Consume up to two suffix characters.
         * C23 (Sprint 160): a _FloatN width may follow the float suffix -
         * `f16`/`f16b`, `f32`, `f64`, `f128`, and the extended-width
         * `f32x`/`f64x`/`f128x` (the `b` of f16b replaces nothing - it
         * marks brain-float).  Bits 4/5/6/7 mark _Float16/_Float32/
         * _Float64/_Float128 (the extended spellings map to the same
         * nearest ZeroCC width as their plain-width counterparts). */
        uint8_t suf = 0;
        for (int ss = 0; ss < 2; ss++) {
            char ch = *s;
            if (ch == 'i' || ch == 'I') suf |= 8;   /* imaginary */
            else if (ch == 'f' || ch == 'F') suf |= 1; /* float */
            else if (ch == 'l' || ch == 'L') suf |= 2; /* long double */
            else break;
            s++; offset++; col++;
        }
        /* Q/q suffix -> __float128 literal (GCC extension).  Bit 5 (0x20)
         * is otherwise unused by the float/integer suffix domains. */
        if (*s == 'Q' || *s == 'q') {
            suf |= 32;   /* __float128 literal */
            s++; offset++; col++;
            /* Sprint 1430: `2.25Qi` imaginary quad (iQ already handled
             * by the suffix loop above). */
            if (*s == 'i' || *s == 'I') { suf |= 8; s++; offset++; col++; }
        }
        /* GNU __bf16 literal suffix `bf16` (no leading f): bit 2 (0x04),
         * unused in the float-suffix domain.  The trailing character
         * must not be alphanumeric (word boundary). */
        if (suf == 0 && (s[0] == 'b' || s[0] == 'B') &&
            (s[1] == 'f' || s[1] == 'F') && s[2] == '1' && s[3] == '6') {
            char nx = s[4];
            if (!((nx >= 'a' && nx <= 'z') || (nx >= 'A' && nx <= 'Z') ||
                  (nx >= '0' && nx <= '9'))) {
                suf |= 4;
                s += 4; offset += 4; col += 4;
            }
        }
        /* C23 decimal suffixes df/dd/dl (either case): _Decimal32/64/128.
         * The BID pattern is computed now, from the numeric text, like
         * the quad pattern below (tok->src is not stable). */
        tok->dec_width = 0;
        tok->dec_lo = 0;
        tok->dec_hi = 0;
        if (suf == 0 && (s[0] == 'd' || s[0] == 'D')) {
            int dw = 0;
            if (s[1] == 'f' || s[1] == 'F') dw = 32;
            else if (s[1] == 'd' || s[1] == 'D') dw = 64;
            else if (s[1] == 'l' || s[1] == 'L') dw = 128;
            if (dw) {
                char nx = s[2];
                if (!((nx >= 'a' && nx <= 'z') || (nx >= 'A' && nx <= 'Z') ||
                      (nx >= '0' && nx <= '9'))) {
                    tok->dec_width = (uint8_t)dw;
                    zc_bid_from_literal(parse_str, (size_t)(endptr_d - parse_str),
                                        dw, &tok->dec_lo, &tok->dec_hi);
                    s += 2; offset += 2; col += 2;
                }
            }
        }
        if (suf & 1) {
            /* C23 _FloatN literal width after the float suffix. Extended
             * spellings first (f32x/f64x/f128x/f16b), then plain width; the
             * trailing character must not be alphanumeric (word boundary).
             * `f16b` is GCC's __bf16 spelling (bit 2), NOT _Float16. */
            const char *w = s;
            struct { const char *sfx; uint8_t bit; } forms[] = {
                {"16b", 4}, {"32x", 64}, {"64x", 128}, {"128x", 128},
                {"16", 16}, {"32", 32}, {"64", 64}, {"128", 128},
            };
            for (size_t fi = 0; fi < sizeof(forms) / sizeof(forms[0]); fi++) {
                size_t fl = strlen(forms[fi].sfx);
                if (strncmp(w, forms[fi].sfx, fl) != 0) continue;
                char nx = w[fl];
                if ((nx >= 'a' && nx <= 'z') || (nx >= 'A' && nx <= 'Z') ||
                    (nx >= '0' && nx <= '9')) continue;
                suf |= forms[fi].bit;
                s = (char *)(w + fl);
                offset += fl;
                col += (int)fl;
                break;
            }
        }
        /* Sprint 1430: `1.0f128i` imaginary _Float128. */
        if ((suf & 128) && (*s == 'i' || *s == 'I')) {
            suf |= 8; s++; offset++; col++;
        }
        tok->int_suffix = suf;
        /* Quad literals (Q alone, or the f128/f64x width bit): compute
         * the correctly-rounded binary128 pattern NOW, from the
         * numeric text (parse_str up to strtod's end - suffix already
         * excluded). Doing it later from tok->src is unsafe: the
         * preprocessed source buffer may be reallocated as lexing
         * proceeds, leaving the pointer dangling. */
        tok->quad_lo = 0;
        tok->quad_hi = 0;
        if (((suf & 32) && !(suf & 1)) || (suf & 128) || (suf & 2)) {
            zc_binary128_from_literal(parse_str, (size_t)(endptr_d - parse_str),
                                      &tok->quad_lo, &tok->quad_hi);
        }
        if (suf & 2) {
            zc_ext80_from_literal(parse_str, (size_t)(endptr_d - parse_str),
                                  &tok->ext80_sig, &tok->ext80_sign_exp);
        }
        tok->len = s - start;
        tok->line = line;
        tok->col = col;
        lx->cur = s; lx->line = line; lx->col = col; lx->offset = offset;
        return 0;
    }

    /* Integer */
    tok->type = TK_NUM;
    errno = 0;
    char *endptr = NULL;
    uint64_t uval = strtoull(parse_str, &endptr, 0);
    if (errno == ERANGE) {
        bool is_base10 = (parse_str[0] != '0' || (parse_str[1] &&
            parse_str[1] != 'x' && parse_str[1] != 'X' &&
            parse_str[1] != 'b' && parse_str[1] != 'B'));
        if (is_base10) {
            /* Decimal constant beyond unsigned long long: constraint
             * violation (gcc warns); clamp to the full unsigned range. */
            uval = ULLONG_MAX;
        } else {
            /* Hex/octal beyond LLONG_MAX: C 6.4.4.1p6 gives hex/octal
             * constants the unsigned long long domain - accumulate the
             * digits with natural two's-complement wrap at 2^64 instead
             * of saturating to LLONG_MAX (0xF0F0F0F0F0F0F0F0 must keep
             * its bit pattern, not become INT64_MAX). */
            int base = (parse_str[1] == 'x' || parse_str[1] == 'X') ? 16 : 8;
            const char *q = (base == 16) ? parse_str + 2 : parse_str;
            uval = 0;
            while (*q) {
                int d;
                if (*q >= '0' && *q <= '9') d = *q - '0';
                else if (*q >= 'a' && *q <= 'f') d = *q - 'a' + 10;
                else if (*q >= 'A' && *q <= 'F') d = *q - 'A' + 10;
                else break;
                if (d >= base) break;
                uval = uval * (uint64_t)base + (uint64_t)d;
                q++;
            }
        }
    }
    tok->num_val = (int64_t)uval;
    tok->int_nondecimal = parse_str[0] == '0';

    size_t consumed_clean = (endptr && endptr > parse_str) ? (size_t)(endptr - parse_str) : 0;
    size_t matched = 0;
    while (*s && matched < consumed_clean) {
        if (*s == '\'') {
            s++; offset++; col++;
            continue;
        }
        matched++;
        s++; offset++; col++;
    }

    /* Parse integer suffixes (U, L, UL, LL, etc.) */
    uint8_t suf = 0;
    const char *p = s;
    while (*p) {
        if (*p == 'u' || *p == 'U') {
            suf |= 1;
            p++; offset++; col++;
        } else if ((*p == 'l' || *p == 'L') && (p[1] == 'l' || p[1] == 'L')) {
            suf |= 4;
            p += 2; offset += 2; col += 2;
        } else if (*p == 'l' || *p == 'L') {
            suf |= 2;
            p++; offset++; col++;
        } else if (*p == 'i' || *p == 'I' || *p == 'j' || *p == 'J') {
            suf |= 8;
            p++; offset++; col++;
        } else if ((*p == 'w' || *p == 'W') && (p[1] == 'b' || p[1] == 'B')) {
            suf |= 16;
            p += 2; offset += 2; col += 2;
        } else {
            break;
        }
    }
    tok->int_suffix = suf;
    s = p;
    tok->len = s - start;
    tok->line = line;
    tok->col = col;

    lx->cur = s; lx->line = line; lx->col = col; lx->offset = offset;
    return 0;
}

/* Scan an identifier or keyword */
static int zero_cc_scan_identifier(ZeroCCLexer *lx, ZeroCCToken *tok) {
    const char *start = lx->cur;
    size_t line = lx->line;
    size_t col = lx->col;
    size_t offset = lx->offset;

    const char *s = lx->cur;
    size_t il = 0;

    while (isalnum((unsigned char)*s) || *s == '_') {
        if (il < sizeof(tok->str_val) - 1) {
            tok->str_val[il++] = *s;
        } else {
            il++;
        }
        s++; offset++; col++;
    }
    if (il >= sizeof(tok->str_val)) {
        lx->cur = s; lx->line = line; lx->col = col; lx->offset = offset;
        snprintf(lx->err_msg, sizeof(lx->err_msg), "identifier exceeds maximum length of 127 characters (got %zu)", il);
        return -1;
    }
    tok->str_val[il] = '\0';

    tok->len = s - start;
    tok->line = line;
    tok->col = col;

    /* Use generated keyword lookup table */
    tok->type = zero_cc_keyword_lookup(tok->str_val, il);

    lx->cur = s; lx->line = line; lx->col = col; lx->offset = offset;
    return 0;
}

/* Scan operators and punctuation */
static int zero_cc_scan_operator(ZeroCCLexer *lx, ZeroCCToken *tok) {
    const char *start = lx->cur;
    size_t line = lx->line;
    size_t col = lx->col;
    size_t offset = lx->offset;

    const char *s = lx->cur;

    /* Three-character operators first */
    if (s[0] == '.' && s[1] == '.' && s[2] == '.') {
        tok->type = TK_ELLIPSIS;
        s += 3; offset += 3; col += 3;
    }
    else if (s[0] == '<' && s[1] == '<' && s[2] == '=') { tok->type = TK_SHL_ASSIGN; s += 3; offset += 3; col += 3; }
    else if (s[0] == '>' && s[1] == '>' && s[2] == '=') { tok->type = TK_SHR_ASSIGN; s += 3; offset += 3; col += 3; }
    /* Two-character operators */
    else if (s[0] == '+' && s[1] == '+') { tok->type = TK_INC; s += 2; offset += 2; col += 2; }
    else if (s[0] == '-' && s[1] == '-') { tok->type = TK_DEC; s += 2; offset += 2; col += 2; }
    else if (s[0] == '+' && s[1] == '=') { tok->type = TK_ADD_ASSIGN; s += 2; offset += 2; col += 2; }
    else if (s[0] == '-' && s[1] == '=') { tok->type = TK_SUB_ASSIGN; s += 2; offset += 2; col += 2; }
    else if (s[0] == '*' && s[1] == '=') { tok->type = TK_MUL_ASSIGN; s += 2; offset += 2; col += 2; }
    else if (s[0] == '/' && s[1] == '=') { tok->type = TK_DIV_ASSIGN; s += 2; offset += 2; col += 2; }
    else if (s[0] == '%' && s[1] == '=') { tok->type = TK_MOD_ASSIGN; s += 2; offset += 2; col += 2; }
    else if (s[0] == '&' && s[1] == '=') { tok->type = TK_AND_ASSIGN; s += 2; offset += 2; col += 2; }
    else if (s[0] == '|' && s[1] == '=') { tok->type = TK_OR_ASSIGN; s += 2; offset += 2; col += 2; }
    else if (s[0] == '^' && s[1] == '=') { tok->type = TK_XOR_ASSIGN; s += 2; offset += 2; col += 2; }
    else if (s[0] == '<' && s[1] == '=') { tok->type = TK_LE; s += 2; offset += 2; col += 2; }
    else if (s[0] == '>' && s[1] == '=') { tok->type = TK_GE; s += 2; offset += 2; col += 2; }
    else if (s[0] == '<' && s[1] == '<') { tok->type = TK_SHL; s += 2; offset += 2; col += 2; }
    else if (s[0] == '>' && s[1] == '>') { tok->type = TK_SHR; s += 2; offset += 2; col += 2; }
    else if (s[0] == '=' && s[1] == '=') { tok->type = TK_EQ; s += 2; offset += 2; col += 2; }
    else if (s[0] == '!' && s[1] == '=') { tok->type = TK_NE; s += 2; offset += 2; col += 2; }
    else if (s[0] == '&' && s[1] == '&') { tok->type = TK_LOGAND; s += 2; offset += 2; col += 2; }
    else if (s[0] == '|' && s[1] == '|') { tok->type = TK_LOGOR; s += 2; offset += 2; col += 2; }
    else if (s[0] == '-' && s[1] == '>') { tok->type = TK_ARROW; s += 2; offset += 2; col += 2; }
    else if (s[0] == ':' && s[1] == ':') { tok->type = TK_COLONCOLON; s += 2; offset += 2; col += 2; }
    /* Preprocessor operators */
    else if (s[0] == '#' && s[1] == '#') { tok->type = TK_PASTE; s += 2; offset += 2; col += 2; }
    else if (*s == '#') { tok->type = TK_HASH; s++; offset++; col++; }
    /* Single-character tokens */
    else if (*s == ';') { tok->type = TK_SEMI; s++; offset++; col++; }
    else if (*s == ':') { tok->type = TK_COLON; s++; offset++; col++; }
    else if (*s == '{') { tok->type = TK_LBRACE; s++; offset++; col++; }
    else if (*s == '}') { tok->type = TK_RBRACE; s++; offset++; col++; }
    else if (*s == '(') { tok->type = TK_LPAREN; s++; offset++; col++; }
    else if (*s == ')') { tok->type = TK_RPAREN; s++; offset++; col++; }
    else if (*s == '[') { tok->type = TK_LBRACKET; s++; offset++; col++; }
    else if (*s == ']') { tok->type = TK_RBRACKET; s++; offset++; col++; }
    else if (*s == ',') { tok->type = TK_COMMA; s++; offset++; col++; }
    else if (*s == '=') { tok->type = TK_ASSIGN; s++; offset++; col++; }
    else if (*s == '+') { tok->type = TK_PLUS; s++; offset++; col++; }
    else if (*s == '-') { tok->type = TK_MINUS; s++; offset++; col++; }
    else if (*s == '*') { tok->type = TK_STAR; s++; offset++; col++; }
    else if (*s == '/') { tok->type = TK_SLASH; s++; offset++; col++; }
    else if (*s == '%') { tok->type = TK_PERCENT; s++; offset++; col++; }
    else if (*s == '&') { tok->type = TK_AMP; s++; offset++; col++; }
    else if (*s == '|') { tok->type = TK_PIPE; s++; offset++; col++; }
    else if (*s == '^') { tok->type = TK_CARET; s++; offset++; col++; }
    else if (*s == '~') { tok->type = TK_TILDE; s++; offset++; col++; }
    else if (*s == '!') { tok->type = TK_BANG; s++; offset++; col++; }
    else if (*s == '<') { tok->type = TK_LT; s++; offset++; col++; }
    else if (*s == '>') { tok->type = TK_GT; s++; offset++; col++; }
    else if (*s == '.') { tok->type = TK_DOT; s++; offset++; col++; }
    else if (*s == '?') { tok->type = TK_QUESTION; s++; offset++; col++; }
    else {
        /* Unknown character - skip and continue */
        s++; offset++; col++;
        tok->type = TK_EOF;
        tok->len = 0;
        lx->cur = s; lx->line = line; lx->col = col; lx->offset = offset;
        return -1;
    }

    tok->len = s - start;
    tok->line = line;
    tok->col = col;

    lx->cur = s; lx->line = line; lx->col = col; lx->offset = offset;
    return 0;
}

#endif /* ZERO_CC_LEXER_SCAN_H */
