#ifndef ZERO_CC_PREPROCESSOR_VA_OPT_H
#define ZERO_CC_PREPROCESSOR_VA_OPT_H

#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/core/buffers.h"

/* C23 6.10.4.2: variadic argument is non-empty iff it contains any
 * non-whitespace preprocessing token. */
static inline bool cpp_va_arg_is_nonempty(const char *s) {
    if (!s) return false;
    while (*s) {
        if (*s != ' ' && *s != '\t' && *s != '\n' && *s != '\r') return true;
        s++;
    }
    return false;
}

static inline bool cpp_va_opt_is_idchar(char c) {
    return isalnum((unsigned char)c) || c == '_';
}

/* Expand C23 __VA_OPT__(content) in a variadic macro replacement list.
 * Returns NULL when no __VA_OPT__ appears (fast path), else a heap string
 * the caller frees after macro substitution. */
static inline char *cpp_expand_va_opt(const char *repl, bool va_nonempty) {
    if (!repl || !strstr(repl, "__VA_OPT__")) return NULL;

    ZeroCCBuffer out;
    zero_cc_buf_init(&out, strlen(repl) + 32);

    const char *p = repl;
    while (*p) {
        if (*p == '"' || *p == '\'') {
            char q = *p;
            zero_cc_buf_putc(&out, *p++);
            while (*p && *p != q) {
                if (*p == '\\' && p[1]) zero_cc_buf_putc(&out, *p++);
                zero_cc_buf_putc(&out, *p++);
            }
            if (*p == q) zero_cc_buf_putc(&out, *p++);
            continue;
        }

        if (strncmp(p, "__VA_OPT__", 10) == 0 &&
            (p == repl || !cpp_va_opt_is_idchar(p[-1])) &&
            !cpp_va_opt_is_idchar(p[10])) {
            const char *q = p + 10;
            while (*q == ' ' || *q == '\t') q++;
            if (*q == '(') {
                q++;
                const char *cstart = q;
                int depth = 1;
                while (*q && depth > 0) {
                    if (*q == '"' || *q == '\'') {
                        char lq = *q++;
                        while (*q && *q != lq) {
                            if (*q == '\\' && q[1]) q++;
                            q++;
                        }
                        if (*q == lq) q++;
                    } else if (*q == '(') {
                        depth++;
                        q++;
                    } else if (*q == ')') {
                        depth--;
                        if (depth > 0) q++;
                    } else {
                        q++;
                    }
                }
                if (depth == 0) {
                    const char *cend = q;
                    q++; /* consume ')' */

                    /* Check for preceding # (stringification, not ##). */
                    size_t trimmed_out = out.length;
                    while (trimmed_out > 0 &&
                           (out.data[trimmed_out - 1] == ' ' ||
                            out.data[trimmed_out - 1] == '\t')) {
                        trimmed_out--;
                    }
                    bool has_hash = (trimmed_out > 0 &&
                                     out.data[trimmed_out - 1] == '#' &&
                                     !(trimmed_out >= 2 &&
                                       out.data[trimmed_out - 2] == '#'));
                    if (has_hash) {
                        out.length = trimmed_out - 1;
                        out.data[out.length] = '\0';
                        zero_cc_buf_putc(&out, '"');
                        if (va_nonempty) {
                            while (cstart < cend && (*cstart == ' ' || *cstart == '\t'))
                                cstart++;
                            while (cend > cstart && (cend[-1] == ' ' || cend[-1] == '\t'))
                                cend--;
                            for (const char *s = cstart; s < cend; s++) {
                                if (*s == '\\' || *s == '"') zero_cc_buf_putc(&out, '\\');
                                zero_cc_buf_putc(&out, *s);
                            }
                        }
                        zero_cc_buf_putc(&out, '"');
                        p = q;
                        continue;
                    }

                    if (va_nonempty) {
                        for (const char *s = cstart; s < cend; s++)
                            zero_cc_buf_putc(&out, *s);
                    } else {
                        /* Placemarker semantics: drop adjacent ## if empty. */
                        if (trimmed_out >= 2 &&
                            out.data[trimmed_out - 1] == '#' &&
                            out.data[trimmed_out - 2] == '#') {
                            out.length = trimmed_out - 2;
                            out.data[out.length] = '\0';
                        } else {
                            const char *after = q;
                            while (*after == ' ' || *after == '\t') after++;
                            if (after[0] == '#' && after[1] == '#') {
                                q = after + 2;
                            }
                        }
                    }
                    p = q;
                    continue;
                }
            }
        }

        zero_cc_buf_putc(&out, *p++);
    }

    return out.data;
}

#endif /* ZERO_CC_PREPROCESSOR_VA_OPT_H */
