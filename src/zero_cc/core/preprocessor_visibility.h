#ifndef ZERO_CC_CORE_PREPROCESSOR_VISIBILITY_H
#define ZERO_CC_CORE_PREPROCESSOR_VISIBILITY_H

#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "zero_cc/core/preprocessor.h"

/* Extract __attribute__((visibility("..."))) / __visibility__("...") at depth 0
 * and emit a __zc_visibility__(...) marker independently of other attributes
 * in the same attribute list (Joint 6.1, Sprint 1505). */
static inline void zc_cpp_emit_visibility_attr(ZeroCCPreprocessor *cpp,
                                               const char *it, size_t il,
                                               ZeroCCBuffer *out,
                                               bool *marker_done) {
    int depth = 0;
    for (const char *q = it; q < it + il; q++) {
        if (*q == '(') {
            if (depth == 0) {
                size_t end = (size_t)(q - it);
                while (end > 0 && (it[end - 1] == ' ' || it[end - 1] == '\t')) end--;
                size_t start = end;
                while (start > 0 && (isalnum((unsigned char)it[start - 1]) || it[start - 1] == '_')) start--;
                size_t nlen = end - start;
                const char *nam = it + start;
                bool is_vis = (nlen == 10 && strncmp(nam, "visibility", 10) == 0) ||
                              (nlen == 14 && strncmp(nam, "__visibility__", 14) == 0);
                if (is_vis) {
                    int nest = 0;
                    const char *close = NULL;
                    for (const char *r = q; r < it + il; r++) {
                        if (*r == '(') nest++;
                        else if (*r == ')' && --nest == 0) { close = r; break; }
                    }
                    if (close) {
                        const char *arg = q + 1;
                        size_t alen = (size_t)(close - arg);
                        char vtext[128];
                        if (alen >= sizeof(vtext)) alen = sizeof(vtext) - 1;
                        memcpy(vtext, arg, alen);
                        vtext[alen] = '\0';
                        size_t saved_line = cpp->line_num;
                        if (*marker_done) zero_cc_buf_puts(out, " ");
                        zero_cc_buf_puts(out, "__zc_visibility__(");
                        zero_cc_cpp_process_text(cpp, vtext, out);
                        cpp->line_num = saved_line;
                        zero_cc_buf_puts(out, ")");
                        *marker_done = true;
                        q = close;
                        continue;
                    }
                }
            }
            depth++;
        } else if (*q == ')') {
            if (depth > 0) depth--;
        }
    }
}

static inline void zc_cpp_emit_cleanup_attr(ZeroCCPreprocessor *cpp,
                                            const char *arg, size_t alen,
                                            ZeroCCBuffer *out,
                                            bool *marker_done) {
    char text[512];
    if (alen >= sizeof(text)) alen = sizeof(text) - 1;
    memcpy(text, arg, alen);
    text[alen] = '\0';
    size_t saved_line = cpp->line_num;
    if (*marker_done) zero_cc_buf_puts(out, " ");
    zero_cc_buf_puts(out, "__zc_cleanup__(");
    zero_cc_cpp_process_text(cpp, text, out);
    cpp->line_num = saved_line;
    zero_cc_buf_puts(out, ")");
    *marker_done = true;
}

#endif /* ZERO_CC_CORE_PREPROCESSOR_VISIBILITY_H */
