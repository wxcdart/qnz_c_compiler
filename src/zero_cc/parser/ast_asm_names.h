#ifndef ZERO_CC_PARSER_AST_ASM_NAMES_H
#define ZERO_CC_PARSER_AST_ASM_NAMES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/parser/parser.h"
#include "zero_cc/semantic/diagnostics.h"

static inline bool zc_asm_names_unique(ZeroCCCompiler *c,
                                       const char *const *names, int count,
                                       const char labels[][64], int label_count) {
    for (int i = 0; i < count; i++) {
        if (!names[i]) continue;
        for (int j = 0; j < i; j++) {
            if (names[j] && strcmp(names[i], names[j]) == 0) {
                diag_report_error_at_token(c, "duplicate asm operand name '%s'", names[i]);
                return false;
            }
        }
        for (int j = 0; j < label_count; j++) {
            if (strcmp(names[i], labels[j]) == 0) {
                diag_report_error_at_token(c, "duplicate asm operand name '%s'", names[i]);
                return false;
            }
        }
    }
    return true;
}

/* Normalize only names to a delimited internal slot, retaining the original
 * numeric/goto grammar. A one-letter name can grow when its slot is 10-15. */
static inline bool zc_asm_resolve_names(ZeroCCCompiler *c, char **template,
                                       const char *const *names, int count) {
    const char *tpl = *template;
    if (!tpl || !strchr(tpl, '%')) return true;
    size_t cap = strlen(tpl);
    char *buf = cap <= (SIZE_MAX - 1) / 2 ? malloc(cap * 2 + 1) : NULL;
    if (!buf) {
        diag_report_error_at_token(c, "internal: out of memory for named asm template");
        return false;
    }
    char *out = buf;
    for (const char *in = tpl; *in;) {
        if (*in != '%' || !in[1]) {
            *out++ = *in++;
            continue;
        }
        if (in[1] == '%') {
            *out++ = *in++;
            *out++ = *in++;
            continue;
        }
        char mod = in[1] != '[' && in[2] == '[' ? in[1] : '\0';
        if ((in[1] != '[' && !mod) || mod == 'l') {
            /* Numeric references and named goto labels stay with the emitter. */
            *out++ = *in++;
            continue;
        }
        const char *name = in + (mod ? 3 : 2);
        const char *close = strchr(name, ']');
        if (!close) {
            diag_report_error_at_token(c, "unclosed named asm operand reference");
            goto fail;
        }
        size_t len = (size_t)(close - name);
        int slot = 0;
        for (; slot < count; slot++) {
            if (names[slot] && strlen(names[slot]) == len &&
                memcmp(name, names[slot], len) == 0) break;
        }
        if (slot == count) {
            diag_report_error_at_token(c, "unknown asm operand name '%.*s'", (int)len, name);
            goto fail;
        }
        char width = '\0';
        if (mod) {
            if (c->tgt.isa == ISA_X86_64 && strchr("bwkq", mod)) {
                width = mod == 'k' ? 'l' : mod;
            } else if (c->tgt.isa == ISA_AARCH64 && (mod == 'w' || mod == 'x')) {
                width = mod == 'w' ? 'l' : 'q';
            } else {
                diag_report_error_at_token(c, "unsupported named asm operand modifier '%c'", mod);
                goto fail;
            }
        }
        *out++ = '%';
        *out++ = '[';
        if (slot >= 10) *out++ = '1';
        *out++ = (char)('0' + slot % 10);
        if (width) *out++ = width;
        *out++ = ']';
        in = close + 1;
    }
    *out = '\0';
    free(*template);
    *template = buf;
    return true;
fail:
    free(buf);
    return false;
}

#endif
