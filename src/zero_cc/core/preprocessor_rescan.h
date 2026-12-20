#ifndef ZERO_CC_PREPROCESSOR_RESCAN_H
#define ZERO_CC_PREPROCESSOR_RESCAN_H

static void cpp_process_text(ZeroCCPreprocessor *cpp, const char *src,
                             ZeroCCBuffer *out, size_t *pending_call);

/* Phase 2 joins a backslash-continued physical line before // ends. The
 * callers count physical newlines themselves when committing the scan. */
static const char *cpp_line_comment_end(const char *p) {
    while (*p && *p != '\n') {
        if (*p == '\\' && p[1] == '\n') p += 2;
        else p++;
    }
    return p;
}

/* Look across preprocessing whitespace without changing source position. */
static const char *cpp_rescan_space(const char *p) {
    for (;;) {
        while (isspace((unsigned char)*p)) p++;
        if (*p == '/' && p[1] == '*') {
            p += 2;
            while (*p && !(*p == '*' && p[1] == '/')) p++;
            if (*p) p += 2;
        } else if (*p == '/' && p[1] == '/') {
            p = cpp_line_comment_end(p + 2);
        } else if (*p == '\\' && p[1] == '\n') {
            p += 2;
        } else {
            return p;
        }
    }
}

/* Find one argument list on the caller stream. Ignore parens in quoted
 * tokens and comments, and do not borrow a partial invocation. */
static const char *cpp_caller_call_end(const char *p) {
    if (*p != '(') return NULL;
    size_t depth = 0;
    for (; *p; p++) {
        if (*p == '\'' || *p == '"') {
            char quote = *p++;
            while (*p && *p != quote) {
                if (*p == '\\' && p[1]) p++;
                p++;
            }
            if (!*p) return NULL;
        } else if (*p == '/' && p[1] == '*') {
            p += 2;
            while (*p && !(*p == '*' && p[1] == '/')) p++;
            if (!*p) return NULL;
            p++;
        } else if (*p == '/' && p[1] == '/') {
            p = cpp_line_comment_end(p + 2);
            if (!*p) return NULL;
        } else if (*p == '(') {
            depth++;
        } else if (*p == ')' && --depth == 0) {
            return p + 1;
        }
    }
    return NULL;
}

/* A terminal function-like name may be recognized only once tokens from the
 * caller are visible. Record an eligible token during ordinary replacement
 * rescan, then resume from that token after the completed replacement's
 * blue paint is popped. Never rescan already emitted tokens before it. */
static void cpp_rescan_replacement(ZeroCCPreprocessor *cpp, const char *body,
                                   const char **caller, ZeroCCBuffer *out,
                                   size_t *pending_call) {
    size_t tail = SIZE_MAX, saved_line = cpp->line_num;
    cpp_process_text(cpp, body, out, &tail);
    cpp->line_num = saved_line;
    cpp->expand_depth--;
    if (cpp->expanding_top >= 0) cpp->expanding_top--;
    while (tail != SIZE_MAX) {
        const char *open = cpp_rescan_space(*caller);
        const char *end = cpp_caller_call_end(open);
        if (!end) {
            if (pending_call && !*open) *pending_call = tail;
            break;
        }
        const char *name = out->data + tail;
        size_t len = strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789");
        size_t suffix = (size_t)(end - *caller);
        char *invocation = malloc(len + suffix + 1);
        if (!invocation) break;
        memcpy(invocation, name, len);
        /* The ordinary invocation parser expects whitespace before '(';
         * keep its line count while treating comments as whitespace. */
        for (const char *p = *caller; p < open; p++)
            invocation[len + (size_t)(p - *caller)] = *p == '\n' ? '\n' : ' ';
        memcpy(invocation + len + (open - *caller), open, (size_t)(end - open));
        invocation[len + suffix] = '\0';
        *caller = end;
        out->length = tail;
        out->data[tail] = '\0';
        tail = SIZE_MAX;
        cpp_process_text(cpp, invocation, out, &tail);
        free(invocation);
    }
}

#endif
