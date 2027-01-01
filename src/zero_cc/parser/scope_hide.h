#ifndef ZERO_CC_PARSER_SCOPE_HIDE_H
#define ZERO_CC_PARSER_SCOPE_HIDE_H

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "zero_cc/types/types.h"
#include "zero_cc/types/registry.h"

/* C11 6.2.1p4: a block-scope declaration hides an outer typedef name or
 * enumeration constant.  Those tables are flat, so the inner declaration gets
 * its own name by renaming its uses up to the end of its scope. */

static inline bool zc_hide_tok_is(const ZeroCCCompiler *c, size_t i, ZeroCCTokType t) {
    return i < c->lex.token_count && c->lex.tokens[i].type == t;
}

/* True when the `{` at `open` starts an enumerator list. */
static inline bool zc_hide_enum_brace(const ZeroCCCompiler *c, size_t open) {
    for (size_t i = open, n = 0; i > 0 && n < 6; n++) {
        ZeroCCTokType t = c->lex.tokens[--i].type;
        if (t == TK_ENUM) return true;
        if (t == TK_SEMI || t == TK_LBRACE || t == TK_RBRACE || t == TK_RPAREN) break;
    }
    return false;
}

/* The token index just past the scope of a declaration at `pos`: the end of a
 * `for` statement for its init clause, else the enclosing block's `}`. */
static inline size_t zc_hide_scope_end(const ZeroCCCompiler *c, size_t pos) {
    int parens = 0;
    size_t i = pos;
    while (i > 0) {
        ZeroCCTokType t = c->lex.tokens[--i].type;
        if (t == TK_LBRACE || t == TK_RBRACE) break;
        if (t == TK_RPAREN) parens++;
        else if (t == TK_LPAREN && parens-- == 0) {
            if (i == 0 || c->lex.tokens[i - 1].type != TK_FOR) break;
            int depth = 0;
            for (i++; i < c->lex.token_count; i++) {
                t = c->lex.tokens[i].type;
                if (t == TK_LPAREN) depth++;
                else if (t == TK_RPAREN && depth-- == 0) break;
            }
            int braces = 0;
            for (i++; i < c->lex.token_count; i++) {
                t = c->lex.tokens[i].type;
                if (t == TK_LBRACE) braces++;
                else if (t == TK_RBRACE && --braces == 0) break;
                else if (t == TK_SEMI && braces == 0) break;
            }
            return i;
        }
    }
    int depth = 0;
    bool in_enum = false;
    for (i = pos; i < c->lex.token_count; i++) {
        if (c->lex.tokens[i].type == TK_LBRACE) depth++;
        else if (c->lex.tokens[i].type == TK_RBRACE && depth-- == 0) {
            /* A declaration inside `enum { ... }` outlives that brace. */
            if (in_enum) break;
            size_t open = pos;
            int back = 0;
            while (open > 0) {
                ZeroCCTokType t = c->lex.tokens[--open].type;
                if (t == TK_RBRACE) back++;
                else if (t == TK_LBRACE && back-- == 0) break;
            }
            if (!zc_hide_enum_brace(c, open)) break;
            in_enum = true;
            depth = 0;
        }
    }
    return i;
}

/* True when the identifier at `i`, inside a struct body, is a member name. */
static inline bool zc_hide_member_name(const ZeroCCCompiler *c, size_t i) {
    if (i + 1 >= c->lex.token_count) return false;
    ZeroCCTokType prev = c->lex.tokens[i - 1].type, next = c->lex.tokens[i + 1].type;
    if (next == TK_RPAREN) return prev == TK_STAR;
    if (next != TK_SEMI && next != TK_COMMA && next != TK_LBRACKET && next != TK_COLON) return false;
    return prev != TK_LBRACE && prev != TK_SEMI && prev != TK_LPAREN && prev != TK_LBRACKET &&
           prev != TK_COLON;
}

/* Rename the ordinary-identifier uses of `name` in [from, scope end); member
 * names, tags and labels are other name spaces. */
static inline void zc_hide_rename(ZeroCCCompiler *c, size_t from, const char *name,
                                  const char *inner) {
    size_t end = zc_hide_scope_end(c, from), body_end = 0;
    for (size_t i = from; i < end; i++) {
        ZeroCCTokType t = c->lex.tokens[i].type;
        ZeroCCTokType prev = i > 0 ? c->lex.tokens[i - 1].type : TK_SEMI;
        if (t == TK_STRUCT || t == TK_UNION) {
            size_t j = i + 1;
            if (zc_hide_tok_is(c, j, TK_IDENT)) j++;
            if (zc_hide_tok_is(c, j, TK_LBRACE)) {
                int depth = 0;
                for (; j < c->lex.token_count; j++) {
                    if (c->lex.tokens[j].type == TK_LBRACE) depth++;
                    else if (c->lex.tokens[j].type == TK_RBRACE && --depth == 0) break;
                }
                if (j > body_end) body_end = j;
            }
            continue;
        }
        if (t != TK_IDENT || strcmp(c->lex.tokens[i].str_val, name) != 0) continue;
        if (prev == TK_DOT || prev == TK_ARROW || prev == TK_GOTO ||
            prev == TK_STRUCT || prev == TK_UNION || prev == TK_ENUM) continue;
        if ((prev == TK_SEMI || prev == TK_LBRACE || prev == TK_RBRACE) &&
            zc_hide_tok_is(c, i + 1, TK_COLON)) continue;
        if (i < body_end && zc_hide_member_name(c, i)) continue;
        if (prev == TK_COMMA && i >= 3) {
            /* `__builtin_offsetof(T, member)` */
            size_t j = i - 1;
            while (j > 0 && c->lex.tokens[j].type != TK_LPAREN) j--;
            if (j > 0 && c->lex.tokens[j - 1].type == TK_IDENT &&
                strcmp(c->lex.tokens[j - 1].str_val, "__builtin_offsetof") == 0) continue;
        }
        snprintf(c->lex.tokens[i].str_val, sizeof(c->lex.tokens[i].str_val), "%s", inner);
    }
}

/* If `name` currently means a typedef or an enumeration constant, give the
 * declaration being parsed a new name, applied from token `from` on. */
static inline void zc_hide_ordinary_name(ZeroCCCompiler *c, size_t from, char *name, size_t cap) {
    if (!c->syms.fn_typedef_base || !name[0]) return; /* file scope */
    if (!zero_cc_find_typedef(c, name) && !zero_cc_find_enum_const(c, name)) return;
    char inner[128];
    snprintf(inner, sizeof(inner), "%.100s~%zu", name, c->anon_struct_seq++);
    zc_hide_rename(c, from, name, inner);
    snprintf(name, cap, "%s", inner);
}

/* `name`, or the interned replacement when the declaration needs one. */
static inline const char *zc_hide_decl_name(ZeroCCCompiler *c, size_t from, const char *name) {
    char buf[128];
    snprintf(buf, sizeof(buf), "%s", name ? name : "");
    zc_hide_ordinary_name(c, from, buf, sizeof(buf));
    return name && strcmp(buf, name) != 0 ? zero_cc_intern_string(c, buf) : name;
}

/* The same for a block-scope typedef, before it is parsed: rename from each
 * declarator that redeclares such a name. `pos` is the `typedef` token. */
static inline void zc_hide_block_typedef(ZeroCCCompiler *c, size_t pos) {
    int parens = 0, braces = 0;
    size_t base = pos + 1;
    while (base < c->lex.token_count &&
           (c->lex.tokens[base].type == TK_CONST || c->lex.tokens[base].type == TK_VOLATILE ||
            c->lex.tokens[base].type == TK_RESTRICT || c->lex.tokens[base].type == TK_ATOMIC))
        base++;
    for (size_t i = pos + 1; i < c->lex.token_count; i++) {
        ZeroCCTokType t = c->lex.tokens[i].type;
        /* `typedef size_t (*f)(...)`: a leading typedef name is the base
         * type, not a declarator, so it must stay visible. */
        if (i == base && t == TK_IDENT) continue;
        if (t == TK_LPAREN) parens++;
        else if (t == TK_RPAREN) parens--;
        else if (t == TK_LBRACE) braces++;
        else if (t == TK_RBRACE) braces--;
        else if (t == TK_SEMI && braces == 0 && parens == 0) return;
        if (t != TK_IDENT || braces != 0 || i + 1 >= c->lex.token_count) continue;
        ZeroCCTokType next = c->lex.tokens[i + 1].type;
        bool plain = parens == 0 && (next == TK_SEMI || next == TK_COMMA ||
                                     next == TK_LBRACKET || next == TK_LPAREN);
        bool grouped = c->lex.tokens[i - 1].type == TK_STAR &&
                       (next == TK_RPAREN || next == TK_LBRACKET);
        if (!plain && !grouped) continue;
        char name[128];
        snprintf(name, sizeof(name), "%s", c->lex.tokens[i].str_val);
        zc_hide_ordinary_name(c, i, name, sizeof(name));
    }
}

#endif /* ZERO_CC_PARSER_SCOPE_HIDE_H */
