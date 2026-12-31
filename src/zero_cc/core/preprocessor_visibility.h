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

/* Sprint 1526: #pragma GCC visibility push(name)/pop. Emit a marker the
 * file-scope loop consumes to adjust the default visibility; returns true
 * when the pragma was a visibility pragma. The name is passed through
 * unchecked so the compiler diagnoses unknown values like the attribute. */
static inline bool zc_cpp_emit_vis_pragma(const char *text, size_t len,
                                          ZeroCCBuffer *out) {
    char buf[256];
    if (len >= sizeof(buf)) len = sizeof(buf) - 1;
    memcpy(buf, text, len);
    buf[len] = '\0';
    const char *q = buf;
    const char *words[3] = {"GCC", "visibility", NULL};
    for (int i = 0; words[i]; i++) {
        while (*q == ' ' || *q == '\t') q++;
        size_t n = strlen(words[i]);
        if (strncmp(q, words[i], n) != 0 ||
            isalnum((unsigned char)q[n]) || q[n] == '_')
            return false;
        q += n;
    }
    while (*q == ' ' || *q == '\t') q++;
    if (strncmp(q, "pop", 3) == 0 &&
        !isalnum((unsigned char)q[3]) && q[3] != '_') {
        zero_cc_buf_puts(out, "__zc_vis_pop__\n");
        return true;
    }
    if (strncmp(q, "push", 4) != 0 ||
        isalnum((unsigned char)q[4]) || q[4] == '_')
        return false;
    q += 4;
    while (*q == ' ' || *q == '\t') q++;
    if (*q != '(') return false;
    q++;
    while (*q == ' ' || *q == '\t') q++;
    const char *start = q;
    while (isalnum((unsigned char)*q) || *q == '_') q++;
    if (q == start) return false;
    zero_cc_buf_puts(out, "__zc_vis_push__(\"");
    for (const char *r = start; r < q; r++) zero_cc_buf_putc(out, *r);
    zero_cc_buf_puts(out, "\")\n");
    return true;
}

static inline bool zc_cpp_vis_pragma_compile(ZeroCCPreprocessor *cpp,
                                             const char *text, size_t len,
                                             ZeroCCBuffer *out) {
    return !cpp->preproc_only && zc_cpp_emit_vis_pragma(text, len, out);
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
