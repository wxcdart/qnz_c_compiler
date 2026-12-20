#ifndef ZERO_CC_JIT_CONST_PTR_EVAL_H
#define ZERO_CC_JIT_CONST_PTR_EVAL_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include "zero_cc/types/types.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/parser/const_eval.h"

/* Sprint 65: constant pointer/address initializer expressions
 * (c-torture compile/20001116-1, execute/const-addr-expr-1,
 * compile/pr43679): built from &global, &global[N], &"str"[N],
 * (cast) prefixes, and integer pointer arithmetic. A pointer-pointer
 * difference of the same base yields an integer. Non-consuming: on
 * failure token_pos is restored. Returns 1 for a pointer result,
 * 2 for an integer (pointer difference) result, 0 on non-match. */
typedef struct {
    int kind;        /* 0 rodata, 1 global, 2 extern, -1 none */
    size_t ro_off;
    int gidx;
    char ext_name[64];
    char base_str[64]; /* string-literal base content (kind 0 identity) */
    int64_t off;     /* byte offset from the base */
    int64_t esz;     /* pointee size for subsequent +/- scaling */
} ZCPAddr;

static inline int zc_cpe_primary(ZeroCCCompiler *c, ZCPAddr *a, int64_t *diff_out);
static inline int zc_eval_const_ptr_expr(ZeroCCCompiler *c, ZCPAddr *out, int64_t *diff_out);
static inline bool zc_cpe_cast_type(ZeroCCCompiler *c, int64_t *psz) {
    /* At `(`: parse `(type)` if the inside is a type name (plus pointer
     * stars: `(char *)`); sets *psz to the pointee size when the type is a
     * pointer. Non-consuming on fail. */
    size_t save = c->lex.token_pos;
    if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_LPAREN) return 0;
    if (!zero_cc_tok_is_type_start(c, c->lex.token_pos + 1)) return 0;
    c->lex.token_pos++;
    ZeroCCType ty = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
        c->lex.token_pos++;
        ty = zero_cc_type_ptr(&ty);
    }
    if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_RPAREN) {
        c->lex.token_pos = save; return 0;
    }
    c->lex.token_pos++;
    if (ty.tag == TYPE_PTR && ty.base) *psz = ty.base->size > 0 ? (int64_t)ty.base->size : 1;
    else if (ty.size > 0) *psz = ty.size;
    else *psz = 1;
    return 1;
}
/* Returns 1 pointer / 2 integer difference / 0 no match (restored). */
static inline int zc_cpe_primary(ZeroCCCompiler *c, ZCPAddr *a, int64_t *diff_out) {
    size_t save = c->lex.token_pos;
    memset(a, 0, sizeof(*a));
    a->kind = -1;
    a->esz = 1;
    /* Sprint 840: cast and grouping prefixes recurse, so the +/- scale
     * is the left operand's type: `(char *)((&arr[2]) - 1)` subtracts
     * in int units inside the grouping, `(char *)(int *)(&arr[2]) - 1`
     * in char units (outermost cast), `((&arr[2])) - 1` in int units. */
    if (c->lex.token_pos < c->lex.token_count &&
        c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
        int64_t psz = 0;
        size_t cast_save = c->lex.token_pos;
        if (zc_cpe_cast_type(c, &psz)) {
            int r = zc_cpe_primary(c, a, diff_out);
            if (r == 1) a->esz = psz > 0 ? psz : 1;
            if (r != 0) return r;
            c->lex.token_pos = cast_save;
            return 0;
        }
        /* Grouping: full expression inside; the evaluator consumes the
         * closing paren.  Only when the inside starts a pointer form,
         * so ordinary parenthesized constants are not swallowed. */
        size_t ip = c->lex.token_pos + 1;
        bool ptr_form = ip < c->lex.token_count &&
            (c->lex.tokens[ip].type == TK_AMP ||
             c->lex.tokens[ip].type == TK_LPAREN ||
             c->lex.tokens[ip].type == TK_STRING ||
             (c->lex.tokens[ip].type == TK_IDENT &&
              find_global_var(c, c->lex.tokens[ip].str_val)));
        if (ptr_form) {
            c->lex.token_pos++;
            int r = zc_eval_const_ptr_expr(c, a, diff_out);
            if (r != 0) return r;
            c->lex.token_pos = save;
            return 0;
        }
    }
    int64_t cast_esz = 0;
    if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_AMP) {
        /* A bare `ident [.member | [i]]*` primary (no &): an array or
         * struct-member global decays to its address (c-torture compile/
         * 930326-1: `long i = s.f - &s.b;`).  Only a known global
         * identifier is accepted, so ordinary constant expressions are
         * not swallowed.  A `(` primary is accepted too when the inside
         * is a global address expression - `(arr + N)` / `((arr + N)->m)`
         * (c-torture execute/builtins/mempcpy-2: `char *p = (char *)(arr
         * + 32);` - the initializer dispatch strips the cast prefix
         * before CPE runs). The LPAREN branch below validates the inside
         * and restores token_pos on any mismatch. */
        if (c->lex.token_pos < c->lex.token_count &&
            ((c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
              find_global_var(c, c->lex.tokens[c->lex.token_pos].str_val)) ||
             c->lex.tokens[c->lex.token_pos].type == TK_LPAREN ||
             c->lex.tokens[c->lex.token_pos].type == TK_STRING)) {
            /* fall through to the IDENT / LPAREN branch below */
        } else {
            c->lex.token_pos = save;
            return 0;
        }
    } else {
        c->lex.token_pos++;
    }
    if (cast_esz > 0) a->esz = cast_esz;
    if (c->lex.token_pos >= c->lex.token_count) { c->lex.token_pos = save; return 0; }
    if (c->lex.tokens[c->lex.token_pos].type == TK_STRING) {
        size_t ro_off = c->out.rodata_section.length;
        zero_cc_buf_put_bytes(&c->out.rodata_section,
            c->lex.tokens[c->lex.token_pos].allocated_str ? c->lex.tokens[c->lex.token_pos].allocated_str : c->lex.tokens[c->lex.token_pos].str_val,
            zero_cc_token_str_len(&c->lex.tokens[c->lex.token_pos]) + 1);
        snprintf(a->base_str, sizeof(a->base_str), "%.*s",
            (int)(sizeof(a->base_str) - 1),
            c->lex.tokens[c->lex.token_pos].allocated_str ? c->lex.tokens[c->lex.token_pos].allocated_str : c->lex.tokens[c->lex.token_pos].str_val);
        c->lex.token_pos++;
        a->kind = 0;
        a->ro_off = ro_off;
        a->esz = 1;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
            c->lex.token_pos++;
            int64_t n = zero_cc_eval_const_expr(c);
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
            a->off += n;
        }
        return 1;
    }
    if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
        char nm[128];
        snprintf(nm, sizeof(nm), "%s", c->lex.tokens[c->lex.token_pos].str_val);
        c->lex.token_pos++;
        ZeroCCGlobalVar *gv = find_global_var(c, nm);
        int64_t esz = 1;
        if (gv) {
            a->kind = 1;
            a->gidx = (int)(gv - c->syms.global_vars);
            a->off = (int64_t)gv->data_offset;
            esz = gv->type.size > 0 ? (int64_t)gv->type.size : 1;
            if (gv->type.tag == TYPE_ARRAY && gv->type.base) {
                esz = gv->type.base->size > 0 ? (int64_t)gv->type.base->size : esz;
            }
        } else {
            bool is_ext = false;
            for (size_t fi = 0; fi < c->syms.function_count; fi++) {
                if (c->syms.functions[fi].is_external &&
                    strcmp(c->syms.functions[fi].name, nm) == 0) { is_ext = true; break; }
            }
            if (!is_ext) { c->lex.token_pos = save; return 0; }
            a->kind = 2;
            snprintf(a->ext_name, sizeof(a->ext_name), "%.*s", (int)(sizeof(a->ext_name) - 1), nm);
        }
        /* Sprint 840: member/index steps interleave (`&s.a[2] - 1`,
         * `&s.rows[1][2]`); track the current object type so each
         * subscript and the trailing +/- scale by the right element
         * size.  `&arr` scales by the whole array, decayed `arr` and
         * `&arr[i]` by the element. */
        if (gv) {
            ZeroCCType mt = gv->type;
            for (;;) {
                if (c->lex.token_pos >= c->lex.token_count) break;
                ZeroCCTokType tt = c->lex.tokens[c->lex.token_pos].type;
                if (tt == TK_LBRACKET) {
                    int64_t step = (mt.tag == TYPE_ARRAY && mt.base && mt.base->size > 0)
                        ? (int64_t)mt.base->size
                        : (mt.size > 0 ? (int64_t)mt.size : 1);
                    c->lex.token_pos++;
                    int64_t n = zero_cc_eval_const_expr(c);
                    if (c->lex.token_pos < c->lex.token_count &&
                        c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                    a->off += n * step;
                    if (mt.base) mt = *mt.base;
                    else { mt.tag = TYPE_INT32; mt.size = (size_t)step; }
                } else if (tt == TK_DOT || tt == TK_ARROW) {
                    bool arrow = (tt == TK_ARROW);
                    c->lex.token_pos++;
                    if (c->lex.token_pos >= c->lex.token_count ||
                        c->lex.tokens[c->lex.token_pos].type != TK_IDENT) {
                        c->lex.token_pos = save; return 0;
                    }
                    const char *mnm = c->lex.tokens[c->lex.token_pos].str_val;
                    c->lex.token_pos++;
                    if (arrow && mt.tag == TYPE_ARRAY && mt.base) mt = *mt.base;
                    if (arrow && mt.tag == TYPE_PTR && mt.base) mt = *mt.base;
                    if (!arrow && mt.tag == TYPE_ARRAY && mt.base) mt = *mt.base;
                    if (mt.tag != TYPE_STRUCT && mt.tag != TYPE_UNION) {
                        c->lex.token_pos = save; return 0;
                    }
                    bool found = false;
                    for (size_t mi = 0; mi < mt.member_count; mi++) {
                        if (strcmp(mt.members[mi].name, mnm) == 0) {
                            const ZeroCCStructMember *m = &mt.members[mi];
                            a->off += (int64_t)m->offset;
                            ZeroCCType next_mt;
                            memset(&next_mt, 0, sizeof(next_mt));
                            if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base) {
                                next_mt = *m->base;
                            } else if (m->tag == TYPE_ARRAY && m->base) {
                                next_mt.tag = TYPE_ARRAY;
                                next_mt.base = m->base;
                                next_mt.size = m->size;
                                next_mt.align = m->align;
                            } else {
                                next_mt.tag = m->tag;
                                next_mt.size = m->size;
                                next_mt.align = m->align;
                                next_mt.base = m->base;
                            }
                            mt = next_mt;
                            found = true;
                            break;
                        }
                    }
                    if (!found) { c->lex.token_pos = save; return 0; }
                } else {
                    break;
                }
            }
            /* Pointee size for a trailing +/-: element size after a
             * subscript/decay, object size for a bare `&object`. */
            if (mt.tag == TYPE_ARRAY && mt.base && mt.base->size > 0 &&
                c->lex.tokens[save].type != TK_AMP) {
                esz = (int64_t)mt.base->size;
            } else if (mt.size > 0) {
                esz = (int64_t)mt.size;
            }
            a->esz = esz;
        } else {
            a->esz = esz;
        }
        return 1;
    }
    if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
        /* & ( balanced ) - the inside is an address expression:
         * IDENT (+N|-N)* (->member)?  (const-addr-expr-1). */
        c->lex.token_pos++;
        int depth = 1;
        /* Nested opening parens: `((B + 1)->m)` / `(B + (N))`. */
        while (c->lex.token_pos < c->lex.token_count &&
               c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
            depth++;
            c->lex.token_pos++;
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STRING) {
            size_t ro_off = c->out.rodata_section.length;
            zero_cc_buf_put_bytes(&c->out.rodata_section,
                c->lex.tokens[c->lex.token_pos].allocated_str ? c->lex.tokens[c->lex.token_pos].allocated_str : c->lex.tokens[c->lex.token_pos].str_val,
                zero_cc_token_str_len(&c->lex.tokens[c->lex.token_pos]) + 1);
            snprintf(a->base_str, sizeof(a->base_str), "%.*s",
                (int)(sizeof(a->base_str) - 1),
                c->lex.tokens[c->lex.token_pos].allocated_str ? c->lex.tokens[c->lex.token_pos].allocated_str : c->lex.tokens[c->lex.token_pos].str_val);
            c->lex.token_pos++;
            a->kind = 0;
            a->ro_off = ro_off;
            a->esz = 1;
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                c->lex.token_pos++;
                int64_t n = zero_cc_eval_const_expr(c);
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                a->off += n;
            }
            while (depth > 0 && c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
                depth--;
                c->lex.token_pos++;
            }
            return 1;
        }
        if (c->lex.token_pos >= c->lex.token_count ||
            c->lex.tokens[c->lex.token_pos].type != TK_IDENT) {
            c->lex.token_pos = save; return 0;
        }
        char base_nm[128];
        snprintf(base_nm, sizeof(base_nm), "%s", c->lex.tokens[c->lex.token_pos].str_val);
        c->lex.token_pos++;
        int64_t off = 0;
        ZeroCCGlobalVar *bgv = find_global_var(c, base_nm);
        int64_t esz = bgv && bgv->type.tag == TYPE_ARRAY && bgv->type.base ?
            (int64_t)(bgv->type.base->size > 0 ? bgv->type.base->size : 1) : 1;
        for (;;) {
            if (c->lex.token_pos >= c->lex.token_count) { c->lex.token_pos = save; return 0; }
            ZeroCCTokType tt = c->lex.tokens[c->lex.token_pos].type;
            if (tt == TK_PLUS || tt == TK_MINUS) {
                c->lex.token_pos++;
                int64_t n = zero_cc_eval_const_expr(c);
                off += (tt == TK_PLUS ? n : -n) * esz;
            } else if (tt == TK_LBRACKET) {
                /* `&arr[i]` / `&x[2*8 + 2]` */
                c->lex.token_pos++;
                int64_t n = zero_cc_eval_const_expr(c);
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                off += n * esz;
            } else if (tt == TK_RPAREN) {
                depth--;
                c->lex.token_pos++;
                if (depth == 0) break;
            } else if (tt == TK_LPAREN) {
                depth++;
                c->lex.token_pos++;
            } else if (tt == TK_ARROW || tt == TK_DOT) {
                /* `(B + N)->m` / `B.m` inside the parens
                 * (const-addr-expr-1: `&((arr + 1)->uaattrid)`). */
                bool arrow = (tt == TK_ARROW);
                c->lex.token_pos++;
                if (c->lex.token_pos >= c->lex.token_count ||
                    c->lex.tokens[c->lex.token_pos].type != TK_IDENT) {
                    c->lex.token_pos = save; return 0;
                }
                const char *mnm = c->lex.tokens[c->lex.token_pos].str_val;
                c->lex.token_pos++;
                if (!bgv) { c->lex.token_pos = save; return 0; }
                ZeroCCType mt = bgv->type;
                if (mt.tag == TYPE_ARRAY && mt.base) mt = *mt.base;
                if (arrow && mt.tag == TYPE_PTR && mt.base) mt = *mt.base;
                if (mt.tag != TYPE_STRUCT && mt.tag != TYPE_UNION) {
                    c->lex.token_pos = save; return 0;
                }
                bool mfound = false;
                for (size_t mi = 0; mi < mt.member_count; mi++) {
                    if (strcmp(mt.members[mi].name, mnm) == 0) {
                        off += (int64_t)mt.members[mi].offset;
                        mfound = true;
                        break;
                    }
                }
                if (!mfound) { c->lex.token_pos = save; return 0; }
            } else {
                c->lex.token_pos = save; return 0;
            }
        }
        if (depth != 0) { c->lex.token_pos = save; return 0; }
        if (!bgv) { c->lex.token_pos = save; return 0; }
        a->kind = 1;
        a->gidx = (int)(bgv - c->syms.global_vars);
        a->off = (int64_t)bgv->data_offset + off;
        a->esz = esz;
        if (cast_esz > 0) a->esz = cast_esz;
        return 1;
    }
    c->lex.token_pos = save;
    return 0;
}
/* Full expression: primary (('+'|'-') (primary | const-int))*;
 * two primaries of the same base -> integer difference (returns 2). */
static inline int zc_eval_const_ptr_expr(ZeroCCCompiler *c, ZCPAddr *out, int64_t *diff_out) {
    size_t save = c->lex.token_pos;
    ZCPAddr a;
    int pr = zc_cpe_primary(c, &a, diff_out);
    if (pr == 0) { c->lex.token_pos = save; return 0; }
    if (pr == 2) return 2;
    for (;;) {
        if (c->lex.token_pos >= c->lex.token_count) break;
        ZeroCCTokType t = c->lex.tokens[c->lex.token_pos].type;
        if (t == TK_PLUS || t == TK_MINUS) {
            size_t p2 = c->lex.token_pos + 1;
            bool minus = (t == TK_MINUS);
            /* A cast prefix before the & is fine: zc_cpe_primary handles
             * `(char *) &...` (c-torture compile/920928-1). */
            if (p2 < c->lex.token_count &&
                (c->lex.tokens[p2].type == TK_AMP || c->lex.tokens[p2].type == TK_LPAREN)) {
                /* pointer - pointer: same base -> integer difference */
                ZCPAddr b;
                size_t before = c->lex.token_pos;
                c->lex.token_pos++;
                if (zc_cpe_primary(c, &b, diff_out) != 1) { c->lex.token_pos = before; break; }
                bool same_base =
                    (a.kind == b.kind) &&
                    (a.kind != 1 || a.gidx == b.gidx) &&
                    (a.kind != 0 || strcmp(a.base_str, b.base_str) == 0) &&
                    (a.kind != 2 || strcmp(a.ext_name, b.ext_name) == 0);
                if (!same_base) { c->lex.token_pos = save; return 0; }
                /* Byte difference (c-torture forms cast to char*; the
                 * common case). */
                *diff_out = (a.off) - (b.off);
                return 2;
            }
            c->lex.token_pos++;
            int64_t n = zero_cc_eval_const_expr(c);
            a.off += minus ? -n * a.esz : n * a.esz;
        } else if (t == TK_RPAREN) {
            /* closing an outer parenthesized initializer `(...)` */
            c->lex.token_pos++;
            break;
        } else {
            break;
        }
    }
    *out = a;
    return 1;
}

/* `(...)`-parenthesized pointer-expression initializer: consume the outer
 * `(`, evaluate, and (if the evaluator did not consume its own closing
 * paren) consume one here. Returns 1 (pointer) / 2 (integer) / 0 (no match,
 * token_pos restored). */
static inline int zc_try_paren_ptr_init(ZeroCCCompiler *c, ZCPAddr *cpa, int64_t *diff_out) {
    size_t save = c->lex.token_pos;
    if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_LPAREN) return 0;
    /* The leading paren may be a cast `(T *)` rather than a wrapper:
     * `(int *) &((arr + 1)->m)` (const-addr-expr-1).  Detect it and let
     * zc_eval's cast loop consume it in place. */
    size_t q = c->lex.token_pos + 1;
    bool looks_cast = false;
    if (q < c->lex.token_count && zero_cc_tok_is_type_start(c, q)) {
        size_t q2 = q;
        (void)zero_cc_parse_type_name_at_pos(c, &q2);
        while (q2 < c->lex.token_count && c->lex.tokens[q2].type == TK_STAR) q2++;
        if (q2 < c->lex.token_count && c->lex.tokens[q2].type == TK_RPAREN) looks_cast = true;
    }
    (void)looks_cast;
    /* Sprint 840: the evaluator consumes cast/grouping prefixes and
     * any trailing +/- itself (`((&arr[2])) - 1`); pre-consuming the
     * outer paren would strand the offset outside it. */
    int r = zc_eval_const_ptr_expr(c, cpa, diff_out);
    if (r != 0) return r;
    c->lex.token_pos = save;
    return 0;
}

/* Sprint 840: grouping/cast prefixes around a function address in a
 * parenthesized-declarator initializer (`{(&f)}`, `= ((&f))`,
 * `(int (*)(void))(&f)`).  Returns the grouping depth to close after
 * the function name; casts are skipped balanced. */
static inline int zc_skip_fn_addr_prefix(ZeroCCCompiler *c) {
    int depth = 0;
    while (c->lex.token_pos < c->lex.token_count &&
           c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
        if (zero_cc_tok_is_type_start(c, c->lex.token_pos + 1)) {
            int d = 0;
            while (c->lex.token_pos < c->lex.token_count) {
                ZeroCCTokType tt = c->lex.tokens[c->lex.token_pos].type;
                c->lex.token_pos++;
                if (tt == TK_LPAREN) d++;
                else if (tt == TK_RPAREN && --d == 0) break;
            }
        } else {
            depth++;
            c->lex.token_pos++;
        }
    }
    return depth;
}

static inline void zc_close_fn_addr_prefix(ZeroCCCompiler *c, int depth) {
    while (depth > 0 && c->lex.token_pos < c->lex.token_count &&
           c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
        depth--;
        c->lex.token_pos++;
    }
}

#endif /* ZERO_CC_JIT_CONST_PTR_EVAL_H */
