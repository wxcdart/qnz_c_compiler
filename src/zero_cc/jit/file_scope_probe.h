#ifndef ZERO_CC_FILE_SCOPE_PROBE_H
#define ZERO_CC_FILE_SCOPE_PROBE_H

#include "zero_cc/jit/compile.h"

static inline size_t zero_cc_find_decl_header_end(const ZeroCCCompiler *c, size_t dstart) {
    int paren = 0, brace = 0;
    bool is_aggregate = (c->lex.tokens[dstart].type == TK_STRUCT ||
                         c->lex.tokens[dstart].type == TK_UNION ||
                         c->lex.tokens[dstart].type == TK_ENUM);
    for (size_t p = dstart; p < c->lex.token_count; p++) {
        ZeroCCTokType tt = c->lex.tokens[p].type;
        if (tt == TK_LPAREN) paren++;
        else if (tt == TK_RPAREN) { if (paren > 0) paren--; }
        else if (tt == TK_LBRACE) {
            if (!is_aggregate && paren == 0 && brace == 0) return p;
            brace++;
        }
        else if (tt == TK_RBRACE) {
            if (brace > 0) brace--;
            if (brace == 0 && paren == 0) return p + 1;
        }
        else if (tt == TK_SEMI && paren == 0 && brace == 0) return p + 1;
    }
    return c->lex.token_count;
}

/* Probe for an initializer in this extern declaration only. The caller
 * retains its original token position and performs the actual parse. */
static inline bool zc_file_scope_extern_has_init(ZeroCCCompiler *c, size_t probe_eq) {
    int p_paren = 0, p_brace = 0, p_bracket = 0;
    bool tag_body_pending = false;
    while (probe_eq < c->lex.token_count) {
        ZeroCCTokType t = c->lex.tokens[probe_eq].type;
        bool at_decl = p_paren == 0 && p_brace == 0 && p_bracket == 0;
        if (t == TK_EOF || (at_decl && t == TK_SEMI)) break;
        if (at_decl && (t == TK_STRUCT || t == TK_UNION)) {
            tag_body_pending = zc_filescope_struct_def_at(c, probe_eq);
        } else if (at_decl && t == TK_ENUM) {
            tag_body_pending = zc_filescope_enum_def_at(c, probe_eq);
        } else if (t == TK_LPAREN) p_paren++;
        else if (t == TK_RPAREN) { if (p_paren > 0) p_paren--; }
        else if (t == TK_LBRACKET) p_bracket++;
        else if (t == TK_RBRACKET) { if (p_bracket > 0) p_bracket--; }
        else if (t == TK_LBRACE) {
            /* Before an initializer, a top-level brace starts a function
             * body unless it is the tag body of the declaration's type. */
            if (at_decl && !tag_body_pending) break;
            if (at_decl) tag_body_pending = false;
            p_brace++;
        } else if (t == TK_RBRACE) { if (p_brace > 0) p_brace--; }
        else if (t == TK_ASSIGN && at_decl) {
            return true;
        }
        probe_eq++;
    }
    return false;
}

#endif
