#ifndef ZERO_CC_PARSER_AST_ASM_NAMES_H
#define ZERO_CC_PARSER_AST_ASM_NAMES_H

#include <stdbool.h>
#include <stddef.h>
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

/* In-place normalization: even the shortest symbolic reference shrinks.
 * x86 uses internal width suffixes; AArch64 uses width prefixes. */
static inline bool zc_asm_resolve_names(ZeroCCCompiler *c, char *tpl,
                                       const char *const *names, int count) {
    if (!tpl) return true;
    char *out = tpl;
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
            return false;
        }
        size_t len = (size_t)(close - name);
        int slot = 0;
        for (; slot < count; slot++) {
            if (names[slot] && strlen(names[slot]) == len &&
                memcmp(name, names[slot], len) == 0) break;
        }
        if (slot == count) {
            diag_report_error_at_token(c, "unknown asm operand name '%.*s'", (int)len, name);
            return false;
        }
        if (slot > 9) {
            diag_report_error_at_token(c, "named asm operand '%s' has slot %d; only slots 0-9 are supported",
                                       names[slot], slot);
            return false;
        }
        char prefix = '\0', suffix = '\0';
        if (mod) {
            if (c->tgt.isa == ISA_X86_64 && strchr("bwkq", mod)) {
                suffix = mod == 'k' ? 'l' : mod;
            } else if (c->tgt.isa == ISA_AARCH64 && (mod == 'w' || mod == 'x')) {
                prefix = mod;
            } else {
                diag_report_error_at_token(c, "unsupported named asm operand modifier '%c'", mod);
                return false;
            }
        }
        *out++ = '%';
        if (prefix) *out++ = prefix;
        *out++ = (char)('0' + slot);
        if (suffix) *out++ = suffix;
        in = close + 1;
    }
    *out = '\0';
    return true;
}

#endif
