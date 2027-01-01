/* Compile-time constant evaluation (Sprint 114 Tier C: converted from
 * const_eval.h; the header keeps the ZCConstVal value model + prototypes). */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "zero_cc/types/types.h"
#include "zero_cc/types/registry.h"
#include "zero_cc/types/global_vars.h"

#include "zero_cc/parser/const_eval.h"  /* ZCConstVal model + prototypes */

/* Forward declarations for recursive functions */
static int zc_classify_type(const ZeroCCType *t);

ZCConstVal parse_conditional(ZeroCCCompiler *c, size_t *pos);
ZCConstVal parse_logical_or(ZeroCCCompiler *c, size_t *pos);
ZCConstVal parse_logical_and(ZeroCCCompiler *c, size_t *pos);
ZCConstVal parse_bitor(ZeroCCCompiler *c, size_t *pos);
ZCConstVal parse_bitxor(ZeroCCCompiler *c, size_t *pos);
ZCConstVal parse_bitand(ZeroCCCompiler *c, size_t *pos);
ZCConstVal parse_equality(ZeroCCCompiler *c, size_t *pos);
ZCConstVal parse_relational(ZeroCCCompiler *c, size_t *pos);
ZCConstVal parse_shift(ZeroCCCompiler *c, size_t *pos);
ZCConstVal parse_additive(ZeroCCCompiler *c, size_t *pos);
ZCConstVal parse_multiplicative(ZeroCCCompiler *c, size_t *pos);
ZCConstVal parse_unary(ZeroCCCompiler *c, size_t *pos);
ZCConstVal parse_primary(ZeroCCCompiler *c, size_t *pos);

int64_t eval_sizeof(ZeroCCCompiler *c, size_t *pos);
int64_t eval_alignof(ZeroCCCompiler *c, size_t *pos);

int64_t zero_cc_eval_const_expr(ZeroCCCompiler *c);

/* Parse a `__zc_vector_size__( <const-expr> )` marker - emitted by the
 * preprocessor in place of `__attribute__((__vector_size__(N)))` (see the
 * __attribute__ special case in core/preprocessor.h). Operates on the
 * caller's token position *pos (either &c->lex.token_pos or a local). On
 * success consumes the marker and returns 1 with *out_size = N (bytes);
 * returns 0 (and leaves *pos untouched) when the current token is not the
 * marker. Called both BEFORE the base type specifier (the attribute may
 * lead: `__attribute__((__vector_size__(16))) short`) and AFTER it
 * (`signed char __attribute__((__vector_size__(16))) V`). N is evaluated
 * as a C constant expression (so `2 * sizeof(long long)` works); N must
 * be positive and <= 512 bytes. */
int zero_cc_parse_vector_attr(ZeroCCCompiler *c, size_t *pos, size_t *out_size) {
    if (!c || !out_size || !pos || *pos >= c->lex.token_count) return 0;
    ZeroCCToken *t = &c->lex.tokens[*pos];
    const char *id = t->type == TK_IDENT ? (t->allocated_str ? t->allocated_str : t->str_val) : NULL;
    if (!id || strcmp(id, "__zc_vector_size__") != 0) return 0;
    if (*pos + 1 >= c->lex.token_count || c->lex.tokens[*pos + 1].type != TK_LPAREN) return 0;
    size_t save = *pos;
    size_t save_tp = c->lex.token_pos;
    c->lex.token_pos = save + 2; /* consume ident + '(' */
    int64_t n = zero_cc_eval_const_expr(c);
    size_t after = c->lex.token_pos;
    c->lex.token_pos = save_tp; /* restore: advance *pos on success below */
    if (after >= c->lex.token_count || c->lex.tokens[after].type != TK_RPAREN) {
        *pos = save;
        return 0;
    }
    *pos = after + 1; /* consume ')' */
    if (n <= 0 || n > 512) {
        *pos = save;
        return 0;
    }
    *out_size = (size_t)n;
    return 1;
}

/* Parse a `__zc_aligned__( <const-expr> )` marker - emitted by the
 * preprocessor in place of `__attribute__((aligned(N)))` / `__aligned__(N)`
 * (see the __attribute__ special case in core/preprocessor.h). Same
 * shape as zero_cc_parse_vector_attr: on success consumes the marker and
 * returns 1 with *out_align = N (bytes); returns 0 (leaving *pos
 * untouched) when the current token is not the marker. N must be positive
 * and <= 4096 bytes. */
int zero_cc_parse_aligned_attr(ZeroCCCompiler *c, size_t *pos, size_t *out_align) {
    if (!c || !out_align || !pos || *pos >= c->lex.token_count) return 0;
    ZeroCCToken *t = &c->lex.tokens[*pos];
    /* C11 `_Alignas(N)` is a real token; `__attribute__((aligned(N)))` is
     * rewritten to the `__zc_aligned__(N)` marker by the preprocessor. */
    if (t->type != TK_ALIGNAS) {
        const char *id = t->type == TK_IDENT ? (t->allocated_str ? t->allocated_str : t->str_val) : NULL;
        if (!id || (strcmp(id, "__zc_aligned__") != 0 && strcmp(id, "_Alignas") != 0)) return 0;
    }
    if (*pos + 1 >= c->lex.token_count || c->lex.tokens[*pos + 1].type != TK_LPAREN) return 0;
    size_t save = *pos;
    size_t save_tp = c->lex.token_pos;
    c->lex.token_pos = save + 2; /* consume ident + '(' */
    int64_t n = zero_cc_eval_const_expr(c);
    size_t after = c->lex.token_pos;
    c->lex.token_pos = save_tp; /* restore: advance *pos on success below */
    if (after >= c->lex.token_count || c->lex.tokens[after].type != TK_RPAREN) {
        *pos = save;
        return 0;
    }
    *pos = after + 1; /* consume ')' */
    if (n <= 0 || n > 4096) {
        *pos = save;
        return 0;
    }
    *out_align = (size_t)n;
    return 1;
}

/* Parse a `__zc_mode__(QI|HI|SI|DI|TI)` marker - emitted by the
 * preprocessor in place of `__attribute__((mode(X)))` / `__mode__(X)`
 * (GNU integer-mode attribute, c-torture execute/memclr).  Same shape as
 * zero_cc_parse_aligned_attr: on success consumes the marker and returns 1
 * with *out_bytes = 1/2/4/8 (QI/HI/SI/DI); TI (16 bytes) has no target type
 * yet and is left unparsed (returns 0). Returns 0 (leaving *pos untouched)
 * when the current token is not the marker. */
int zero_cc_parse_mode_attr(ZeroCCCompiler *c, size_t *pos, size_t *out_bytes) {
    if (!c || !out_bytes || !pos || *pos >= c->lex.token_count) return 0;
    ZeroCCToken *t = &c->lex.tokens[*pos];
    const char *id = t->type == TK_IDENT ? (t->allocated_str ? t->allocated_str : t->str_val) : NULL;
    if (!id || strcmp(id, "__zc_mode__") != 0) return 0;
    if (*pos + 1 >= c->lex.token_count || c->lex.tokens[*pos + 1].type != TK_LPAREN) return 0;
    /* Consume the whole `__zc_mode__(...)` group. Recognized mode names map
     * to a byte count; anything else (byte, word, ...) still consumes the
     * marker (it must never leak into the token stream) but reports 0, so
     * callers leave the type unchanged. */
    size_t close = *pos + 2;
    while (close < c->lex.token_count && c->lex.tokens[close].type != TK_RPAREN) close++;
    if (close >= c->lex.token_count) return 0;
    size_t bytes = 0;
    if (close == *pos + 3) { /* single-token argument at *pos + 2 */
        ZeroCCToken *a = &c->lex.tokens[close - 1];
        const char *mk = a->type == TK_IDENT ? (a->allocated_str ? a->allocated_str : a->str_val) : NULL;
        size_t ml = mk ? strlen(mk) : 0;
        /* Mode names appear as `QI`, `__QI__` or `QImode` (GCC accepts all
         * three); the width is the element count in bytes. */
#define ZC_MODE_NAME(mk, ml, N) \
    (((ml) == 2 && strncmp((mk), N, 2) == 0) || \
     ((ml) == 6 && strncmp((mk), "__" N "__", 6) == 0) || \
     ((ml) == 5 && strncmp((mk), N "mode", 5) == 0))
        if (mk && ZC_MODE_NAME(mk, ml, "QI")) bytes = 1;
        else if (mk && ZC_MODE_NAME(mk, ml, "HI")) bytes = 2;
        else if (mk && ZC_MODE_NAME(mk, ml, "SI")) bytes = 4;
        else if (mk && ZC_MODE_NAME(mk, ml, "DI")) bytes = 8;
#undef ZC_MODE_NAME
    }
    *out_bytes = bytes;
    *pos = close + 1;
    return 1;
}

/* Silently consume any trailing `__zc_mode__(...)` markers in contexts
 * where the mode attribute is not applied (struct members, after a
 * typedef alias name, function parameters). Before mode() support the
 * attribute was stripped by the preprocessor entirely, so skipping
 * preserves that behavior instead of leaking the marker into the
 * declarator (parse error). */
void zero_cc_skip_mode_attr(ZeroCCCompiler *c) {
    size_t probe = 0;
    while (zero_cc_parse_mode_attr(c, &c->lex.token_pos, &probe)) { /* drain */ }
}

/* Parse a `__zc_alias__( "target" )` marker - emitted by the preprocessor
 * in place of `__attribute__((alias("target")))` (GNU symbol aliasing).
 * On success consumes the marker and returns 1 with *out_target pointing
 * at the target name (a token string valid for the compilation); returns 0
 * (leaving *pos untouched) when the current token is not the marker. */
int zero_cc_parse_alias_attr(ZeroCCCompiler *c, size_t *pos, const char **out_target) {
    if (!c || !out_target || !pos || *pos >= c->lex.token_count) return 0;
    ZeroCCToken *t = &c->lex.tokens[*pos];
    const char *id = t->type == TK_IDENT ? (t->allocated_str ? t->allocated_str : t->str_val) : NULL;
    if (!id || strcmp(id, "__zc_alias__") != 0) return 0;
    if (*pos + 1 >= c->lex.token_count || c->lex.tokens[*pos + 1].type != TK_LPAREN) return 0;
    if (*pos + 2 >= c->lex.token_count || c->lex.tokens[*pos + 2].type != TK_STRING) return 0;
    if (*pos + 3 >= c->lex.token_count || c->lex.tokens[*pos + 3].type != TK_RPAREN) return 0;
    const ZeroCCToken *st = &c->lex.tokens[*pos + 2];
    *out_target = st->allocated_str ? st->allocated_str : st->str_val;
    *pos = *pos + 4;
    return 1;
}

bool zero_cc_tok_is_type_start(ZeroCCCompiler *c, size_t pos) {
    ZeroCCTokType t = c->lex.tokens[pos].type;
    if (t == TK_INT || t == TK_CHAR || t == TK_VOID || t == TK_STRUCT ||
        t == TK_UNION || t == TK_ENUM || t == TK_FLOAT_KW || t == TK_DOUBLE_KW ||
        t == TK_BOOL_KW || t == TK_SIGNED || t == TK_UNSIGNED ||
        t == TK_SHORT || t == TK_LONG || t == TK_ATOMIC ||
        t == TK_CONST || t == TK_VOLATILE || t == TK_RESTRICT ||
        t == TK_STATIC || t == TK_CONSTEXPR || t == TK_THREAD_LOCAL ||
        t == TK_TYPEOF || t == TK_TYPEOF_UNQUAL) {
        return true;
    }
    if (t == TK_IDENT) {
        const char *name = c->lex.tokens[pos].str_val;
        return zero_cc_find_typedef(c, name) != NULL ||
               zero_cc_tok_is_complex_spec(name) ||
               strcmp(name, "__int128") == 0 ||
               strcmp(name, "__int128_t") == 0 ||
               strcmp(name, "__uint128_t") == 0 ||
               strcmp(name, "__float128") == 0 ||
               strcmp(name, "_Float16") == 0 ||
               strcmp(name, "_Float32") == 0 ||
               strcmp(name, "_Float64") == 0 ||
               strcmp(name, "_Float128") == 0 ||
               strcmp(name, "_Float32x") == 0 ||
               strcmp(name, "_Float64x") == 0;
    }
    return false;
}

/* Size/alignment of a plain-identifier operand for sizeof(expr)/_Alignof(expr):
 * resolve against local symbols first, then the global variable table.
 * An optional [index] suffix selects the array element size.
 * Returns 0 when the operand's type cannot be determined at parse time.
 * On success the operand (incl. any [..] suffix) is consumed from *pos.
 * Runtime VLA operand: returns SIZE_MAX and reports the VLA param/local's
 * c->loc.syms index in *out_vla_local plus the product of the CONSTANT
 * dimensions stripped by [..] suffixes in *out_vla_strip (the remaining
 * VLA size lives in the runtime slot, loaded via NODE_VLA_SLOT). Pass
 * NULL/NULL for *out* in constant-expression contexts. */
size_t zero_cc_sizeof_ident_size(ZeroCCCompiler *c, size_t *pos, bool has_paren,
                                               int *out_vla_local, unsigned *out_vla_strip) {
    bool row_deref = false;
    size_t at = *pos;
    if (out_vla_local && c->lex.tokens[at].type == TK_STAR && at + 2 < c->lex.token_count &&
        c->lex.tokens[at + 1].type == TK_IDENT) {
        ZeroCCTokType after = c->lex.tokens[at + 2].type;
        ZeroCCSym *p = zero_cc_find_local(c, c->lex.tokens[at + 1].str_val);
        /* `*p` is one row, so it is sized like `p[0]`: from the bound saved
         * at the declaration, not by evaluating the bound again. */
        bool vm_row = p && p->type.base && zc_type_chain_has_vla(*p->type.base) &&
            (p->type.tag == TYPE_PTR || (!p->is_param && p->type.tag == TYPE_ARRAY &&
                                         p->type.base->tag == TYPE_ARRAY));
        if (vm_row &&
            (!has_paren || after == TK_RPAREN) && after != TK_LBRACKET && after != TK_DOT &&
            after != TK_ARROW && after != TK_LPAREN && after != TK_INC && after != TK_DEC) {
            row_deref = true;
            at++;
        }
    }
    if (c->lex.tokens[at].type != TK_IDENT) return 0;
    const char *name = c->lex.tokens[at].str_val;
    ZeroCCType ty;
    bool found = false;
    ZeroCCSym *ls = zero_cc_find_local(c, name);
    if (ls && ls->type.size > 0) { ty = ls->type; found = true; }
    if (!found) {
        void *tls = zero_cc_find_tls(c, name);
        if (tls) {
            for (size_t i = 0; i < c->thread_local_count; i++) {
                if (strcmp(c->thread_locals[i].name, name) == 0) {
                    ty = c->thread_locals[i].type;
                    found = true;
                    break;
                }
            }
        }
    }
    if (!found) {
        ZeroCCGlobalVar *gv = find_global_var(c, name);
        if (gv && gv->type.size > 0) { ty = gv->type; found = true; }
    }
    if (!found) {
        /* Function name (not a call): decays to a function pointer
         * (C99 6.3.2.1) - sizeof of the name is the pointer size.  An extern
         * OBJECT registered in the function table (is_object) holds the
         * variable's type in return_type: use it so `sizeof extern_arr[i]`
         * computes the element size instead of a dangling 8 (c-torture
         * split-path-6). */
        bool fn_call = (*pos + 1 < c->lex.token_count &&
                        c->lex.tokens[*pos + 1].type == TK_LPAREN);
        ZeroCCFunction *fn = fn_call ? NULL : zero_cc_find_function(c, name);
        if (fn) {
            if (fn->is_object) { ty = fn->return_type; found = true; }
            else { (*pos)++; return 8; }
        }
    }
    if (!found) return 0;
    /* Only a plain `ident` or `ident[...]` operand is handled here.  A
     * member access (`->`/`.`), call, or inc/dec suffix means the operand
     * is a full postfix expression: consume only the identifier here and
     * the rest dangles, stalling the parser (and yielding the pointer's
     * size instead of the member's).  Fall through to the expression-type
     * walker (zero_cc_type_of_equality), which consumes the whole chain. */
    if (at + 1 < c->lex.token_count) {
        ZeroCCTokType after = c->lex.tokens[at + 1].type;
        if (after == TK_DOT || after == TK_ARROW || after == TK_LPAREN ||
            after == TK_INC || after == TK_DEC) {
            return 0;
        }
    }
    size_t cur = at + 1; /* consume the identifier */
    unsigned depth_count = 0;
    if (row_deref) {
        ty = *ty.base;
        depth_count = 1;
    }
    /* Chained subscripts (a[i], a[i][j], p[i]): each `[...]` reduces the
     * type to its element/pointee, so `sizeof a[i][j]` yields the innermost
     * element size (c-torture split-path-6 uses a single subscript).
     * When the peeled array still contains a VLA dim deeper down, the
     * peeled dim is a CONSTANT factor dividing the runtime slot size. */
    unsigned strip = 1;
    while (cur < c->lex.token_count && c->lex.tokens[cur].type == TK_LBRACKET) {
        /* a[expr] -> element size */
        size_t q = cur;
        q++; /* [ */
        int depth = 1;
        while (q < c->lex.token_count && depth > 0) {
            if (c->lex.tokens[q].type == TK_LBRACKET) depth++;
            else if (c->lex.tokens[q].type == TK_RBRACKET) depth--;
            q++;
        }
        cur = q; /* past ] */
        depth_count++;
        if (ty.tag == TYPE_ARRAY && ty.base) {
            if (zc_type_chain_has_vla(*ty.base) &&
                ty.base->size > 0 && ty.size > 0 && (ty.size % ty.base->size) == 0) {
                strip *= (unsigned)(ty.size / ty.base->size);
            }
            ty = *ty.base;
        } else if (ty.tag == TYPE_PTR && ty.base) {
            ty = *ty.base;
        }
    }
    /* A postfix continuation after the subscript chain (e.g.
     * `sizeof(arr[i].field)`) means the operand is a full postfix
     * expression: leave `*pos` untouched and fall through to
     * zero_cc_type_of_equality. */
    if (cur < c->lex.token_count) {
        ZeroCCTokType after = c->lex.tokens[cur].type;
        /* An identifier is not the whole parenthesized operand if a
         * binary or comma operator follows it. Let the type walker parse it. */
        if (has_paren && after != TK_RPAREN) return 0;
        if (has_paren && after == TK_RPAREN && cur + 1 < c->lex.token_count) {
            ZeroCCTokType next_after = c->lex.tokens[cur + 1].type;
            if (next_after == TK_DOT || next_after == TK_ARROW ||
                next_after == TK_LBRACKET || next_after == TK_INC ||
                next_after == TK_DEC) {
                return 0;
            }
        }
        if (after == TK_DOT || after == TK_ARROW || after == TK_LPAREN ||
            after == TK_INC || after == TK_DEC) {
            return 0;
        }
    }
    /* A zero-size record would return 0 with the operand consumed; leave it
     * to the type walker, which sizes or rejects it. */
    if (!ty.size && (ty.tag == TYPE_STRUCT || ty.tag == TYPE_UNION))
        return 0;
    *pos = cur;
    if (out_vla_local && ls && zc_type_chain_has_vla(ty)) {
        *out_vla_local = (int)(ls - c->loc.syms);
        if (out_vla_strip) *out_vla_strip = strip;
        /* A row of a variably modified object is sized by its element, not by
         * the object's slot. Report which saved value holds it. */
        if (ty.tag == TYPE_ARRAY && depth_count > 0) {
            if (depth_count > ZC_VM_LEVELS) {
                diag_report_error_at_token(c, "'sizeof' of this variable-length array row is not supported yet");
                c->diag.had_error = 1;
            }
            /* A negative index asks lowering for one row's size. */
            *out_vla_local = -(int)((ls - c->loc.syms) + (depth_count - 1) * ZC_VM_SYM_SPAN) - 2;
            if (out_vla_strip) *out_vla_strip = 1;
        }
        return SIZE_MAX;
    }
    return ty.size;
}

/* A pointer declared after `struct F;` keeps the incomplete snapshot when
 * the definition follows in the same block; size it from the registry. */
static void zc_type_refresh_record(ZeroCCCompiler *c, ZeroCCType *t)
{
    if ((t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) || t->size ||
        t->member_count || !t->struct_name[0])
        return;
    const ZeroCCType *st = zero_cc_find_struct(c, t->struct_name);
    if (st && st->member_count)
        *t = *st;
}

/* A zero-size struct/union with no members is also how a GNU empty struct
 * looks, so a tag counts as never defined only when no `name {` appears
 * anywhere in the unit. */
bool zc_tag_is_never_defined(ZeroCCCompiler *c, const char *name)
{
    if (!name || !name[0] || strncmp(name, "__anon_", 7) == 0)
        return false;
    for (size_t i = 0; i + 1 < c->lex.token_count; i++) {
        if (c->lex.tokens[i].type != TK_IDENT ||
            strcmp(c->lex.tokens[i].str_val, name) != 0)
            continue;
        const ZeroCCToken *next = &c->lex.tokens[i + 1];
        if (next->type == TK_LBRACE ||
            (next->type == TK_IDENT && strncmp(next->str_val, "__attribute", 11) == 0))
            return false;
    }
    return true;
}

/* C11 6.5.3.4p1: sizeof/_Alignof shall not be applied to an incomplete type. */
bool zc_type_is_never_defined(ZeroCCCompiler *c, ZeroCCType *type)
{
    zc_type_refresh_record(c, type);
    const ZeroCCType *t = type;
    while (t && t->tag == TYPE_ARRAY)
        t = t->base;
    if (!t || (t->tag != TYPE_STRUCT && t->tag != TYPE_UNION) || t->size ||
        t->member_count)
        return false;
    return zc_tag_is_never_defined(c, t->struct_name);
}

/* C11 6.7p7, 6.9.1p7: a defined object or parameter needs a complete type. */
void zc_require_complete_object(ZeroCCCompiler *c, ZeroCCType *type,
                                const char *name)
{
    if (zc_type_is_never_defined(c, type))
        diag_report_error_at_token(c, "storage size of '%s' isn't known",
                                   name ? name : "");
}

size_t zero_cc_sizeof_ident_align(ZeroCCCompiler *c, size_t *pos, bool has_paren) {
    if (c->lex.tokens[*pos].type != TK_IDENT) return 0;
    const char *name = c->lex.tokens[*pos].str_val;
    ZeroCCType ty;
    bool found = false;
    ZeroCCSym *ls = zero_cc_find_local(c, name);
    if (ls && ls->type.align > 0) { ty = ls->type; found = true; }
    if (!found) {
        void *tls = zero_cc_find_tls(c, name);
        if (tls) {
            for (size_t i = 0; i < c->thread_local_count; i++) {
                if (strcmp(c->thread_locals[i].name, name) == 0) {
                    ty = c->thread_locals[i].type;
                    found = true;
                    break;
                }
            }
        }
    }
    if (!found) {
        ZeroCCGlobalVar *gv = find_global_var(c, name);
        if (gv && gv->type.align > 0) { ty = gv->type; found = true; }
    }
    if (!found) {
        /* Function name (not a call): pointer alignment. Extern objects
         * (is_object) hold the variable type in return_type. */
        bool fn_call = (*pos + 1 < c->lex.token_count &&
                        c->lex.tokens[*pos + 1].type == TK_LPAREN);
        ZeroCCFunction *fn = fn_call ? NULL : zero_cc_find_function(c, name);
        if (fn) {
            if (fn->is_object) { ty = fn->return_type; found = true; }
            else { (*pos)++; return fn->align > 0 ? fn->align : 8; }
        }
    }
    if (!found) return 0;
    /* See zero_cc_sizeof_ident_size: postfix continuations after the
     * identifier must be handled by the expression-type walker. */
    if (*pos + 1 < c->lex.token_count) {
        ZeroCCTokType after = c->lex.tokens[*pos + 1].type;
        if (after == TK_DOT || after == TK_ARROW || after == TK_LPAREN ||
            after == TK_INC || after == TK_DEC) {
            return 0;
        }
    }
    size_t cur = *pos + 1; /* consume the identifier */
    while (cur < c->lex.token_count && c->lex.tokens[cur].type == TK_LBRACKET) {
        size_t q = cur;
        q++;
        int depth = 1;
        while (q < c->lex.token_count && depth > 0) {
            if (c->lex.tokens[q].type == TK_LBRACKET) depth++;
            else if (c->lex.tokens[q].type == TK_RBRACKET) depth--;
            q++;
        }
        cur = q;
        if (ty.tag == TYPE_ARRAY && ty.base) {
            ty = *ty.base;
        } else if (ty.tag == TYPE_PTR && ty.base) {
            ty = *ty.base;
        }
    }
    if (cur < c->lex.token_count) {
        ZeroCCTokType after = c->lex.tokens[cur].type;
        if (has_paren && after != TK_RPAREN) return 0;
        if (has_paren && after == TK_RPAREN && cur + 1 < c->lex.token_count) {
            ZeroCCTokType next_after = c->lex.tokens[cur + 1].type;
            if (next_after == TK_DOT || next_after == TK_ARROW ||
                next_after == TK_LBRACKET || next_after == TK_INC ||
                next_after == TK_DEC) {
                return 0;
            }
        }
        if (after == TK_DOT || after == TK_ARROW || after == TK_LPAREN ||
            after == TK_INC || after == TK_DEC) {
            return 0;
        }
    }
    if (!ty.size && (ty.tag == TYPE_STRUCT || ty.tag == TYPE_UNION))
        return 0;
    *pos = cur;
    return ty.align ? ty.align : 1;
}
int64_t eval_sizeof(ZeroCCCompiler *c, size_t *pos)
{
    (*pos)++; /* consume TK_SIZEOF */
    bool has_paren = false;
    if (c->lex.tokens[*pos].type == TK_LPAREN && c->lex.tokens[*pos + 1].type != TK_LBRACE) {
        has_paren = true;
        (*pos)++; /* consume '(' */
    }
    ZeroCCType ty;
    bool is_type_operand = zero_cc_tok_is_type_start(c, *pos);
    /* `sizeof(type)` / `sizeof(type *)` / `sizeof(t arr[])`: a type name
     * (including pointer/array suffixes) needs the type parser; the
     * expression grammar treats `*` as multiplication and fails. */
    if (is_type_operand) {
        ty = zero_cc_parse_type_name_at_pos(c, pos);
    } else {
        size_t id_sz = zero_cc_sizeof_ident_size(c, pos, has_paren, NULL, NULL);
        if (id_sz == SIZE_MAX) {
            /* Runtime VLA size in a constant-expression context: invalid C
             * (the dimension is not a constant); report 0 and move on. */
            if (has_paren && c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
            return 0;
        }
        if (id_sz > 0) {
            if (has_paren && c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
            return (int64_t)id_sz;
        }
        ty = has_paren ? zero_cc_type_of_equality(c, pos) : zero_cc_type_of_unary(c, pos);
    }
    /* `sizeof (a, b)` - comma operator inside the parens: the operand's
     * type is that of the LAST expression (C99 6.5.17). */
    if (has_paren) {
        while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_COMMA) {
            (*pos)++;
            ty = zero_cc_type_of_equality(c, pos);
        }
    }
    /* Compound literal operand: `sizeof (struct s){ 1, 2 }` - the closing
     * paren (if any) precedes the brace group; value is the type size. */
    bool sz_paren_done = false;
    {
        size_t probe = *pos;
        if (has_paren && probe < c->lex.token_count &&
            c->lex.tokens[probe].type == TK_RPAREN) {
            probe++;
        }
        while (probe < c->lex.token_count && c->lex.tokens[probe].type == TK_STAR) probe++;
        if (probe < c->lex.token_count && c->lex.tokens[probe].type == TK_LBRACE) {
            zc_complete_array_from_init(c, &ty, probe); /* `sizeof (T[]){...}` */
            *pos = probe;
            int bd = 0;
            while (*pos < c->lex.token_count) {
                if (c->lex.tokens[*pos].type == TK_LBRACE) bd++;
                else if (c->lex.tokens[*pos].type == TK_RBRACE) {
                    bd--;
                    if (bd == 0) { (*pos)++; break; }
                }
                (*pos)++;
            }
            sz_paren_done = has_paren;
        }
    }
    if (ty.is_bitfield)
        diag_report_error_at_token(c, "'sizeof' applied to a bit-field");
    if (has_paren && !sz_paren_done && c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
    if (!is_type_operand || sz_paren_done) {
        ty = zc_type_symbol_postfix(c, pos, ty);
    }
    if (zc_type_is_never_defined(c, &ty))
        diag_report_error_at_token(c, "'sizeof' applied to an incomplete type");
    return ty.size;
}

int64_t eval_alignof(ZeroCCCompiler *c, size_t *pos)
{
    (*pos)++; /* consume TK_ALIGNOF */
    bool has_paren = false;
    if (c->lex.tokens[*pos].type == TK_LPAREN) {
        has_paren = true;
        (*pos)++; /* consume '(' */
    }
    ZeroCCType ty;
    if (zero_cc_tok_is_type_start(c, *pos)) {
        ty = zero_cc_parse_type_name_at_pos(c, pos);
    } else {
        size_t id_al = zero_cc_sizeof_ident_align(c, pos, has_paren);
        if (id_al > 0) {
            if (has_paren && c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
            return (int64_t)id_al;
        }
        ty = has_paren ? zero_cc_type_of_equality(c, pos) : zero_cc_type_of_unary(c, pos);
    }
    if (ty.is_bitfield)
        diag_report_error_at_token(c, "'_Alignof' applied to a bit-field");
    if (zc_type_is_never_defined(c, &ty))
        diag_report_error_at_token(c, "'_Alignof' applied to an incomplete type");
    if (has_paren && c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
    return ty.align ? ty.align : 1;
}

/* GCC's type_class for an argument after the default conversions: every
 * integer kind is 1, arrays and functions decay to pointer (5). */
static int zc_classify_type(const ZeroCCType *t) {
    if (t->is_complex) return 9;
    if (t->tag == TYPE_PTR || t->tag == TYPE_ARRAY || t->is_func || t->is_func_ptr) return 5;
    if (t->tag == TYPE_STRUCT) return 12;
    if (t->tag == TYPE_UNION) return 13;
    if (t->tag == TYPE_VOID) return 0;
    return zero_cc_type_is_floating(t) ? 8 : 1;
}

ZCConstVal parse_conditional(ZeroCCCompiler *c, size_t *pos)
{
    ZCConstVal left = parse_logical_or(c, pos);
    if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_QUESTION) {
        (*pos)++;
        /* GNU `a ?: b` yields a when it is non-zero. */
        ZCConstVal t = c->lex.tokens[*pos].type == TK_COLON ? left : parse_conditional(c, pos);
        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_COLON) (*pos)++;
        ZCConstVal f = parse_conditional(c, pos);
        left = zc_cv_is_true(left) ? t : f;
        if (zc_cv_typed(t) && zc_cv_typed(f)) left = zc_cv_typed_arm(left, t, f);
        else if (t.int_tag != f.int_tag) left.int_tag = TYPE_VOID;
    }
    return left;
}

ZCConstVal parse_logical_or(ZeroCCCompiler *c, size_t *pos)
{
    ZCConstVal left = parse_logical_and(c, pos);
    while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LOGOR) {
        (*pos)++;
        ZCConstVal right = parse_logical_and(c, pos);
        left = zc_cv_int(zc_cv_is_true(left) || zc_cv_is_true(right));
        left.int_tag = TYPE_INT32;
    }
    return left;
}

ZCConstVal parse_logical_and(ZeroCCCompiler *c, size_t *pos)
{
    ZCConstVal left = parse_bitor(c, pos);
    while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LOGAND) {
        (*pos)++;
        ZCConstVal right = parse_bitor(c, pos);
        left = zc_cv_int(zc_cv_is_true(left) && zc_cv_is_true(right));
        left.int_tag = TYPE_INT32;
    }
    return left;
}

ZCConstVal parse_bitor(ZeroCCCompiler *c, size_t *pos)
{
    ZCConstVal left = parse_bitxor(c, pos);
    while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_PIPE) {
        (*pos)++;
        ZCConstVal right = parse_bitxor(c, pos);
        if (zc_cv_typed(left) && zc_cv_typed(right)) {
            left = zc_cv_typed_binop(TK_PIPE, left, right);
        } else if (left.w128 || right.w128) {  /* 128-bit (Sprint 109) */
            left = zc_cv_promote128(left);
            right = zc_cv_promote128(right);
            left.i = left.i | right.i;
            left.hi = left.hi | right.hi;
            left.signed_ = left.signed_ && right.signed_;
        } else {
            { bool sg = left.signed_ && right.signed_;
              left = zc_cv_int(left.i | right.i); left.signed_ = sg; }
        }
    }
    return left;
}

ZCConstVal parse_bitxor(ZeroCCCompiler *c, size_t *pos)
{
    ZCConstVal left = parse_bitand(c, pos);
    while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_CARET) {
        (*pos)++;
        ZCConstVal right = parse_bitand(c, pos);
        if (zc_cv_typed(left) && zc_cv_typed(right)) {
            left = zc_cv_typed_binop(TK_CARET, left, right);
        } else if (left.w128 || right.w128) {  /* 128-bit (Sprint 109) */
            left = zc_cv_promote128(left);
            right = zc_cv_promote128(right);
            left.i = left.i ^ right.i;
            left.hi = left.hi ^ right.hi;
            left.signed_ = left.signed_ && right.signed_;
        } else {
            { bool sg = left.signed_ && right.signed_;
              left = zc_cv_int(left.i ^ right.i); left.signed_ = sg; }
        }
    }
    return left;
}

ZCConstVal parse_bitand(ZeroCCCompiler *c, size_t *pos)
{
    ZCConstVal left = parse_equality(c, pos);
    while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_AMP) {
        (*pos)++;
        ZCConstVal right = parse_equality(c, pos);
        if (zc_cv_typed(left) && zc_cv_typed(right)) {
            left = zc_cv_typed_binop(TK_AMP, left, right);
        } else if (left.w128 || right.w128) {  /* 128-bit (Sprint 109) */
            left = zc_cv_promote128(left);
            right = zc_cv_promote128(right);
            left.i = left.i & right.i;
            left.hi = left.hi & right.hi;
            left.signed_ = left.signed_ && right.signed_;
        } else {
            { bool sg = left.signed_ && right.signed_;
              left = zc_cv_int(left.i & right.i); left.signed_ = sg; }
        }
    }
    return left;
}

ZCConstVal parse_equality(ZeroCCCompiler *c, size_t *pos)
{
    ZCConstVal left = parse_relational(c, pos);
    while (*pos < c->lex.token_count) {
        ZeroCCTokType op = c->lex.tokens[*pos].type;
        if (op == TK_EQ || op == TK_NE) {
            (*pos)++;
            ZCConstVal right = parse_relational(c, pos);
            if (zc_cv_typed(left) && zc_cv_typed(right))
                left = zc_cv_typed_binop(op, left, right);
            else if (op == TK_EQ)
                left = zc_cv_eq(left, right);
            else
                left = zc_cv_ne(left, right);
        } else {
            break;
        }
    }
    return left;
}

ZCConstVal parse_relational(ZeroCCCompiler *c, size_t *pos)
{
    ZCConstVal left = parse_shift(c, pos);
    while (true) {
        ZeroCCTokType op = c->lex.tokens[*pos].type;
        if (op == TK_LT || op == TK_GT || op == TK_LE || op == TK_GE) {
            (*pos)++;
            ZCConstVal right = parse_shift(c, pos);
            left = zc_cv_typed(left) && zc_cv_typed(right)
                       ? zc_cv_typed_binop(op, left, right) : zc_cv_cmp(op, left, right);
        } else {
            break;
        }
    }
    return left;
}

ZCConstVal parse_shift(ZeroCCCompiler *c, size_t *pos)
{
    ZCConstVal left = parse_additive(c, pos);
    while (true) {
        ZeroCCTokType op = c->lex.tokens[*pos].type;
        if (op == TK_SHL || op == TK_SHR) {
            (*pos)++;
            ZCConstVal right = parse_additive(c, pos);
            unsigned n = (unsigned)right.i;
            if (zc_cv_typed(left) && zc_cv_typed(right)) {
                left = zc_cv_typed_binop(op, left, right);
            } else if (left.w128 && left.kind == ZC_CV_INT) {
                /* 128-bit shift: counts up to 127 are meaningful (Sprint 109) */
                uint64_t lo = (uint64_t)left.i, hi = left.hi;
                if (n >= 128) { lo = 0; hi = 0; }
                else if (op == TK_SHL) {
                    if (n >= 64) { hi = lo << (n - 64); lo = 0; }
                    else { hi = (hi << n) | (lo >> (64 - n)); lo <<= n; }
                } else {
                    bool neg = left.signed_ && (hi >> 63) != 0;
                    uint64_t fill = neg ? ~0ULL : 0;
                    if (n >= 64) { lo = hi >> (n - 64); hi = fill; }
                    else { lo = (lo >> n) | (hi << (64 - n)); hi = (hi >> n) | (neg ? ~0ULL : 0); }
                }
                ZCConstVal r = zc_cv_int((int64_t)lo);
                r.hi = hi;
                r.w128 = true;
                r.signed_ = left.signed_;
                left = r;
            } else {
                unsigned long ul = (unsigned long)left.i;
                unsigned long ur = (unsigned long)right.i;
                if (ur >= 64) ur = 0; /* avoid UB; C99 leaves it undefined anyway */
                if (op == TK_SHL) {
                    bool l_signed = left.signed_;
                    left = zc_cv_int((int64_t)(ul << ur));
                    left.signed_ = l_signed;
                } else {
                    /* C99 6.5.7: >> on a SIGNED operand is an arithmetic
                     * (sign-extending) shift; on unsigned it is logical.
                     * signed_ carries the operand signedness (Sprint 1043). */
                    bool l_unsigned = !left.signed_;
                    if (l_unsigned) {
                        left = zc_cv_int((int64_t)(ul >> ur));
                        left.signed_ = false;
                    } else {
                        left = zc_cv_int((int64_t)left.i >> ur);
                    }
                }
            }
        } else {
            break;
        }
    }
    return left;
}

struct ZcCheckedConst {
    ZcConstCheckStatus status;
    size_t token;
};

static ZCConstVal zc_const_check_failure(ZeroCCCompiler *c, ZcConstCheckStatus status,
                                         size_t token) {
    if (c->checked_const->status == ZC_CONST_CHECK_OK) {
        c->checked_const->status = status;
        c->checked_const->token = token;
    }
    return zc_cv_int(0);
}

static ZCConstVal zc_const_unsigned_binop(ZeroCCTokType op, ZeroCCType type,
                                         ZCConstVal a, ZCConstVal b) {
    uint64_t l = (uint64_t)a.i, r = (uint64_t)b.i;
    uint64_t v = op == TK_PLUS ? l + r : op == TK_MINUS ? l - r :
        op == TK_STAR ? l * r : !r ? 0 : op == TK_SLASH ? l / r : l % r;
    return zc_cv_cast(zc_cv_int((int64_t)v), type);
}

/* Bounded address arithmetic has its own conversions and diagnostics. */
static ZCConstVal zc_const_checked_binop(ZeroCCCompiler *c, ZeroCCTokType op, size_t token,
                                         ZeroCCType type, ZCConstVal a, ZCConstVal b) {
    if (c->checked_const->status != ZC_CONST_CHECK_OK) return zc_cv_int(0);
    if (a.kind != ZC_CV_INT || b.kind != ZC_CV_INT || a.w128 || b.w128 ||
        (type.tag != TYPE_INT32 && type.tag != TYPE_UINT32 &&
         type.tag != TYPE_INT64 && type.tag != TYPE_UINT64))
        return zc_const_check_failure(c, ZC_CONST_CHECK_UNSUPPORTED, token);
    a = zc_cv_cast(a, type);
    b = zc_cv_cast(b, type);
    bool quotient = op == TK_SLASH || op == TK_PERCENT;
    if (quotient && !b.i) return zc_const_check_failure(c, ZC_CONST_CHECK_ZERO_DIVISOR, token);
    if (!a.signed_) return zc_const_unsigned_binop(op, type, a, b);
    int64_t min = type.tag == TYPE_INT32 ? INT32_MIN : INT64_MIN;
    int64_t max = type.tag == TYPE_INT32 ? INT32_MAX : INT64_MAX;
    if (quotient && a.i == min && b.i == -1)
        return zc_const_check_failure(c, ZC_CONST_CHECK_OVERFLOW, token);
    if (op == TK_PLUS) {
        if ((b.i > 0 && a.i > max - b.i) || (b.i < 0 && a.i < min - b.i))
            return zc_const_check_failure(c, ZC_CONST_CHECK_OVERFLOW, token);
        return zc_cv_add(a, b);
    }
    if (op == TK_MINUS) {
        if ((b.i > 0 && a.i < min + b.i) || (b.i < 0 && a.i > max + b.i))
            return zc_const_check_failure(c, ZC_CONST_CHECK_OVERFLOW, token);
        return zc_cv_sub(a, b);
    }
    if (op == TK_STAR) {
        uint64_t l = a.i < 0 ? -(uint64_t)a.i : (uint64_t)a.i;
        uint64_t r = b.i < 0 ? -(uint64_t)b.i : (uint64_t)b.i;
        uint64_t bound = (a.i < 0) != (b.i < 0) ? -(uint64_t)min : (uint64_t)max;
        if (r && l > bound / r) return zc_const_check_failure(c, ZC_CONST_CHECK_OVERFLOW, token);
        return zc_cv_mul(a, b);
    }
    return op == TK_SLASH ? zc_cv_div(a, b) : zc_cv_mod(a, b);
}

ZcConstCheckStatus zc_eval_bounded_integer_offset(ZeroCCCompiler *c, size_t start, size_t end,
                                                ZCConstVal *out, size_t *bad_token) {
    struct ZcCheckedConst check = {0};
    struct ZcCheckedConst *saved = c->checked_const;
    c->checked_const = &check;
    size_t p = start;
    ZCConstVal result = parse_multiplicative(c, &p);
    c->checked_const = saved;
    if (p != end) return ZC_CONST_CHECK_UNSUPPORTED;
    if (check.status != ZC_CONST_CHECK_OK) {
        *bad_token = check.token;
        return check.status;
    }
    if (result.kind != ZC_CV_INT || result.w128) return ZC_CONST_CHECK_UNSUPPORTED;
    *out = result;
    return ZC_CONST_CHECK_OK;
}

static ZCConstVal zc_const_ordinary_binop(ZeroCCTokType op, ZCConstVal a, ZCConstVal b) {
    if (zc_cv_typed(a) && zc_cv_typed(b)) return zc_cv_typed_binop(op, a, b);
    return op == TK_PLUS ? zc_cv_add(a, b) : op == TK_MINUS ? zc_cv_sub(a, b) :
        op == TK_STAR ? zc_cv_mul(a, b) : op == TK_SLASH ? zc_cv_div(a, b) : zc_cv_mod(a, b);
}

ZCConstVal parse_additive(ZeroCCCompiler *c, size_t *pos)
{
    size_t type_pos = *pos;
    ZeroCCType left_type;
    ZCConstVal left = parse_multiplicative(c, pos);
    while (true) {
        ZeroCCTokType op = c->lex.tokens[*pos].type;
        if (op == TK_PLUS || op == TK_MINUS) {
            size_t at = (*pos)++;
            ZCConstVal right = parse_multiplicative(c, pos);
            if (c->checked_const) {
                if (type_pos != at) left_type = zero_cc_type_of_multiplicative(c, &type_pos);
                if (type_pos != at) return zc_const_check_failure(c, ZC_CONST_CHECK_UNSUPPORTED, at);
                type_pos++;
                ZeroCCType right_type = zero_cc_type_of_multiplicative(c, &type_pos);
                if (type_pos != *pos) return zc_const_check_failure(c, ZC_CONST_CHECK_UNSUPPORTED, at);
                left_type = zc_type_arithmetic_result(left_type, right_type);
                left = zc_const_checked_binop(c, op, at, left_type, left, right);
            } else left = zc_const_ordinary_binop(op, left, right);
        } else {
            break;
        }
    }
    return left;
}

ZCConstVal parse_multiplicative(ZeroCCCompiler *c, size_t *pos)
{
    size_t type_pos = *pos;
    ZeroCCType left_type;
    ZCConstVal left = parse_unary(c, pos);
    while (true) {
        ZeroCCTokType op = c->lex.tokens[*pos].type;
        if (op == TK_STAR || op == TK_SLASH || op == TK_PERCENT) {
            size_t at = (*pos)++;
            ZCConstVal right = parse_unary(c, pos);
            if (c->checked_const) {
                if (type_pos != at) left_type = zero_cc_type_of_unary(c, &type_pos);
                if (type_pos != at) return zc_const_check_failure(c, ZC_CONST_CHECK_UNSUPPORTED, at);
                type_pos++;
                ZeroCCType right_type = zero_cc_type_of_unary(c, &type_pos);
                if (type_pos != *pos) return zc_const_check_failure(c, ZC_CONST_CHECK_UNSUPPORTED, at);
                left_type = zc_type_arithmetic_result(left_type, right_type);
                left = zc_const_checked_binop(c, op, at, left_type, left, right);
            } else left = zc_const_ordinary_binop(op, left, right);
        } else {
            break;
        }
    }
    return left;
}

static bool ctfe_is_assign_op(ZeroCCTokType t) {
    return t == TK_ASSIGN || t == TK_ADD_ASSIGN || t == TK_SUB_ASSIGN ||
           t == TK_MUL_ASSIGN || t == TK_DIV_ASSIGN || t == TK_MOD_ASSIGN ||
           t == TK_AND_ASSIGN || t == TK_OR_ASSIGN || t == TK_XOR_ASSIGN ||
           t == TK_SHL_ASSIGN || t == TK_SHR_ASSIGN;
}

static ZCConstVal ctfe_apply_assign_op(ZeroCCTokType op, ZCConstVal old_v, ZCConstVal rhs) {
    switch (op) {
        case TK_ASSIGN:     return rhs;
        case TK_ADD_ASSIGN: return zc_cv_add(old_v, rhs);
        case TK_SUB_ASSIGN: return zc_cv_sub(old_v, rhs);
        case TK_MUL_ASSIGN: return zc_cv_mul(old_v, rhs);
        case TK_DIV_ASSIGN: return zc_cv_div(old_v, rhs);
        case TK_MOD_ASSIGN: return zc_cv_mod(old_v, rhs);
        case TK_AND_ASSIGN: return zc_cv_int(old_v.i & rhs.i);
        case TK_OR_ASSIGN:  return zc_cv_int(old_v.i | rhs.i);
        case TK_XOR_ASSIGN: return zc_cv_int(old_v.i ^ rhs.i);
        case TK_SHL_ASSIGN: return zc_cv_int(old_v.i << rhs.i);
        case TK_SHR_ASSIGN: return zc_cv_int(old_v.i >> rhs.i);
        default:            return rhs;
    }
}

static ssize_t ctfe_find_local_idx(ZeroCCCompiler *c, const char *name) {
    for (size_t li = c->ctfe_local_count; li > c->ctfe_local_base; li--) {
        if (c->ctfe_local_names[li - 1] &&
            strcmp(c->ctfe_local_names[li - 1], name) == 0) {
            return (ssize_t)(li - 1);
        }
    }
    return -1;
}

static ssize_t ctfe_find_param_idx(ZeroCCCompiler *c, const char *name) {
    for (size_t pi = 0; pi < c->ctfe_param_count; pi++) {
        if (c->ctfe_param_names[pi] &&
            strcmp(c->ctfe_param_names[pi], name) == 0) {
            return (ssize_t)pi;
        }
    }
    return -1;
}

static ZCConstVal ctfe_read_local(ZeroCCCompiler *c, size_t idx) {
    if (c->ctfe_local_kinds[idx] == (uint8_t)ZC_CV_PTR) {
        return zc_cv_ptr((uint8_t *)(uintptr_t)c->ctfe_local_values_i[idx],
                         c->ctfe_local_elem_sizes ? c->ctfe_local_elem_sizes[idx] : 1,
                         c->ctfe_local_elem_tags ? c->ctfe_local_elem_tags[idx] : TYPE_INT8);
    }
    if (c->ctfe_local_bufs && c->ctfe_local_bufs[idx]) {
        uint32_t esz = (c->ctfe_local_elem_sizes && c->ctfe_local_elem_sizes[idx]) ? c->ctfe_local_elem_sizes[idx] : 4;
        uint8_t etag = (c->ctfe_local_elem_tags && c->ctfe_local_elem_tags[idx]) ? c->ctfe_local_elem_tags[idx] : TYPE_INT32;
        return zc_cv_deref(zc_cv_ptr(c->ctfe_local_bufs[idx], esz, etag), 0);
    }
    ZCConstVal v = zc_cv_int(0);
    v.kind = (ZCConstValKind)c->ctfe_local_kinds[idx];
    v.i = c->ctfe_local_values_i[idx];
    v.r = c->ctfe_local_values_r[idx];
    return v;
}

static void ctfe_write_local(ZeroCCCompiler *c, size_t idx, ZCConstVal val) {
    if (c->ctfe_local_bufs && c->ctfe_local_bufs[idx] &&
        c->ctfe_local_kinds[idx] != (uint8_t)ZC_CV_PTR) {
        uint32_t esz = (c->ctfe_local_elem_sizes && c->ctfe_local_elem_sizes[idx]) ? c->ctfe_local_elem_sizes[idx] : 4;
        uint8_t etag = (c->ctfe_local_elem_tags && c->ctfe_local_elem_tags[idx]) ? c->ctfe_local_elem_tags[idx] : TYPE_INT32;
        ZCConstVal p = zc_cv_ptr(c->ctfe_local_bufs[idx], esz, etag);
        zc_cv_store(p, 0, val);
        ZCConstVal rv = zc_cv_deref(p, 0);
        c->ctfe_local_values_i[idx] = rv.i;
        c->ctfe_local_values_r[idx] = rv.r;
        return;
    }
    c->ctfe_local_values_i[idx] = val.i;
    c->ctfe_local_values_r[idx] = val.r;
    c->ctfe_local_kinds[idx] = (uint8_t)val.kind;
    if (val.kind == ZC_CV_PTR && c->ctfe_local_elem_sizes && c->ctfe_local_elem_tags) {
        c->ctfe_local_elem_sizes[idx] = val.ptr_elem_size;
        c->ctfe_local_elem_tags[idx] = val.ptr_elem_tag;
    }
}

static ZCConstVal ctfe_read_param(ZeroCCCompiler *c, size_t pi) {
    if (c->ctfe_param_kinds[pi] == (uint8_t)ZC_CV_PTR) {
        return zc_cv_ptr((uint8_t *)(uintptr_t)c->ctfe_param_values_i[pi],
                         c->ctfe_param_elem_sizes[pi] ? c->ctfe_param_elem_sizes[pi] : 1,
                         c->ctfe_param_elem_tags[pi]);
    }
    ZCConstVal v = zc_cv_int(0);
    v.kind = (ZCConstValKind)c->ctfe_param_kinds[pi];
    v.i = c->ctfe_param_values_i[pi];
    v.r = c->ctfe_param_values_r[pi];
    return v;
}

static void ctfe_write_param(ZeroCCCompiler *c, size_t pi, ZCConstVal val) {
    c->ctfe_param_values_i[pi] = val.i;
    c->ctfe_param_values_r[pi] = val.r;
    c->ctfe_param_kinds[pi] = (uint8_t)val.kind;
    if (val.kind == ZC_CV_PTR) {
        c->ctfe_param_elem_sizes[pi] = val.ptr_elem_size;
        c->ctfe_param_elem_tags[pi] = val.ptr_elem_tag;
    }
}

static ZCConstVal parse_postfix(ZeroCCCompiler *c, size_t *pos) {
    ZCConstVal v = parse_primary(c, pos);
    while (*pos < c->lex.token_count) {
        ZeroCCTokType pt = c->lex.tokens[*pos].type;
        if (pt == TK_LBRACKET) {
            (*pos)++; /* consume '[' */
            ZCConstVal idx = parse_conditional(c, pos);
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RBRACKET) (*pos)++;
            ZCConstVal ptr_val = (v.kind == ZC_CV_PTR) ? v : idx;
            int64_t index_val = (v.kind == ZC_CV_PTR) ? idx.i : v.i;
            if (*pos < c->lex.token_count && ctfe_is_assign_op(c->lex.tokens[*pos].type)) {
                ZeroCCTokType op = c->lex.tokens[*pos].type;
                (*pos)++;
                ZCConstVal rhs = parse_conditional(c, pos);
                ZCConstVal old_v = (op == TK_ASSIGN) ? zc_cv_int(0) : zc_cv_deref(ptr_val, index_val);
                ZCConstVal new_v = ctfe_apply_assign_op(op, old_v, rhs);
                zc_cv_store(ptr_val, index_val, new_v);
                v = new_v;
            } else if (*pos < c->lex.token_count &&
                       (c->lex.tokens[*pos].type == TK_INC || c->lex.tokens[*pos].type == TK_DEC)) {
                bool is_inc = (c->lex.tokens[*pos].type == TK_INC);
                (*pos)++;
                ZCConstVal old_v = zc_cv_deref(ptr_val, index_val);
                ZCConstVal new_v = is_inc ? zc_cv_add(old_v, zc_cv_int(1))
                                          : zc_cv_sub(old_v, zc_cv_int(1));
                zc_cv_store(ptr_val, index_val, new_v);
                v = old_v;
            } else {
                v = zc_cv_deref(ptr_val, index_val);
            }
        } else {
            break;
        }
    }
    return v;
}

ZCConstVal parse_unary(ZeroCCCompiler *c, size_t *pos)
{
    ZeroCCTokType t = c->lex.tokens[*pos].type;
    if (t == TK_PLUS) {
        (*pos)++;
        ZCConstVal v = parse_unary(c, pos);
        return zc_cv_typed(v) ? zc_cv_typed_unary(TK_PLUS, v) : v;
    }
    if (t == TK_MINUS) {
        size_t at = (*pos)++;
        ZCConstVal v = parse_unary(c, pos);
        if (c->checked_const) {
            size_t type_pos = at;
            ZeroCCType type = zero_cc_type_of_unary(c, &type_pos);
            if (type_pos != *pos) return zc_const_check_failure(c, ZC_CONST_CHECK_UNSUPPORTED, at);
            return zc_const_checked_binop(c, TK_MINUS, at, type, zc_cv_int(0), v);
        }
        if (v.kind == ZC_CV_COMPLEX) return zc_cv_complex(-v.r, -v.im);
        if (v.kind == ZC_CV_FLOAT) return zc_cv_float(-v.r);
        return zc_cv_typed(v) ? zc_cv_typed_unary(TK_MINUS, v) : zc_cv128_neg(v);
    }
    if (t == TK_TILDE) {
        (*pos)++;
        ZCConstVal v = parse_unary(c, pos);
        if (v.kind == ZC_CV_INT && v.w128) {  /* 128-bit (Sprint 109) */
            v.i = ~v.i;
            v.hi = ~v.hi;
            return v;
        }
        if (zc_cv_typed(v)) return zc_cv_typed_unary(TK_TILDE, v);
        { ZCConstVal r = zc_cv_int(~v.i); r.signed_ = v.signed_; return r; }
    }
    if (t == TK_BANG) {
        (*pos)++;
        ZCConstVal r = zc_cv_int(!zc_cv_is_true(parse_unary(c, pos)));
        r.int_tag = TYPE_INT32;
        return r;
    }
    if (t == TK_SIZEOF || t == TK_ALIGNOF) {
        ZCConstVal v = zc_cv_int(t == TK_SIZEOF ? eval_sizeof(c, pos)
                                                : eval_alignof(c, pos));
        v.signed_ = false;  /* size_t */
        v.int_tag = zc_target_size_type(c).tag;
        return v;
    }
    if (t == TK_STAR) {
        int star_depth = 0;
        while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_STAR) {
            star_depth++;
            (*pos)++;
        }
        ZCConstVal ptr_val = (*pos < c->lex.token_count &&
                              (c->lex.tokens[*pos].type == TK_INC || c->lex.tokens[*pos].type == TK_DEC))
                             ? parse_unary(c, pos)
                             : parse_postfix(c, pos);
        for (int s = 1; s < star_depth; s++) ptr_val = zc_cv_deref(ptr_val, 0);
        if (*pos < c->lex.token_count && ctfe_is_assign_op(c->lex.tokens[*pos].type)) {
            ZeroCCTokType op = c->lex.tokens[*pos].type;
            (*pos)++;
            ZCConstVal rhs = parse_conditional(c, pos);
            ZCConstVal old_v = (op == TK_ASSIGN) ? zc_cv_int(0) : zc_cv_deref(ptr_val, 0);
            ZCConstVal new_v = ctfe_apply_assign_op(op, old_v, rhs);
            zc_cv_store(ptr_val, 0, new_v);
            return new_v;
        }
        return zc_cv_deref(ptr_val, 0);
    }
    if (t == TK_INC || t == TK_DEC) {
        bool is_inc = (t == TK_INC);
        (*pos)++; /* consume '++' or '--' */
        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_STAR) {
            (*pos)++; /* consume '*' */
            ZCConstVal ptr_val = parse_unary(c, pos);
            ZCConstVal old_v = zc_cv_deref(ptr_val, 0);
            ZCConstVal new_v = is_inc ? zc_cv_add(old_v, zc_cv_int(1))
                                      : zc_cv_sub(old_v, zc_cv_int(1));
            zc_cv_store(ptr_val, 0, new_v);
            return new_v;
        }
        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_IDENT) {
            const char *name = c->lex.tokens[*pos].str_val;
            ssize_t li = ctfe_find_local_idx(c, name);
            ssize_t pi = (li < 0) ? ctfe_find_param_idx(c, name) : -1;
            if (li >= 0 || pi >= 0) {
                (*pos)++; /* consume ident */
                ZCConstVal cur = (li >= 0) ? ctfe_read_local(c, (size_t)li)
                                           : ctfe_read_param(c, (size_t)pi);
                if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LBRACKET) {
                    (*pos)++;
                    ZCConstVal idx = parse_conditional(c, pos);
                    if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RBRACKET) (*pos)++;
                    ZCConstVal old_v = zc_cv_deref(cur, idx.i);
                    ZCConstVal new_v = is_inc ? zc_cv_add(old_v, zc_cv_int(1))
                                              : zc_cv_sub(old_v, zc_cv_int(1));
                    zc_cv_store(cur, idx.i, new_v);
                    return new_v;
                }
                ZCConstVal new_v = is_inc ? zc_cv_add(cur, zc_cv_int(1))
                                          : zc_cv_sub(cur, zc_cv_int(1));
                if (li >= 0) ctfe_write_local(c, (size_t)li, new_v);
                else ctfe_write_param(c, (size_t)pi, new_v);
                return new_v;
            }
        }
        ZCConstVal v = parse_unary(c, pos);
        return is_inc ? zc_cv_add(v, zc_cv_int(1)) : zc_cv_sub(v, zc_cv_int(1));
    }
    if (t == TK_AMP) {
        size_t save = *pos;
        (*pos)++; /* consume '&' */
        /* Check for &((Type *)0)->member offsetof pattern */
        int open_parens = 0;
        while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LPAREN) {
            if (*pos + 1 < c->lex.token_count && zero_cc_tok_is_type_start(c, *pos + 1)) {
                break; /* start of type cast */
            }
            open_parens++;
            (*pos)++;
        }
        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LPAREN &&
            *pos + 1 < c->lex.token_count && zero_cc_tok_is_type_start(c, *pos + 1)) {
            (*pos)++; /* consume '(' */
            ZeroCCType ty = zero_cc_parse_type_name_at_pos(c, pos);
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
            int64_t base_val = parse_unary(c, pos).i;
            if (open_parens > 0 && *pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RPAREN) {
                (*pos)++;
                open_parens--;
            }
            if (ty.tag == TYPE_PTR && ty.base) ty = *ty.base;
            int64_t total_offset = 0;
            while (*pos < c->lex.token_count) {
                if (c->lex.tokens[*pos].type == TK_ARROW || c->lex.tokens[*pos].type == TK_DOT) {
                    (*pos)++;
                    if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_IDENT) {
                        const char *mname = c->lex.tokens[*pos].str_val;
                        (*pos)++;
                        bool found = false;
                        if (ty.tag == TYPE_STRUCT || ty.tag == TYPE_UNION) {
                            for (size_t m = 0; m < ty.member_count; m++) {
                                if (strcmp(ty.members[m].name, mname) == 0) {
                                    if (ty.members[m].is_bitfield) break;
                                    total_offset += (int64_t)ty.members[m].offset;
                                    if (ty.members[m].base && (ty.members[m].tag == TYPE_STRUCT || ty.members[m].tag == TYPE_UNION)) {
                                        ty = *ty.members[m].base;
                                    } else if (ty.members[m].base && ty.members[m].tag == TYPE_ARRAY) {
                                        ty.base = ty.members[m].base;
                                        ty.tag = TYPE_ARRAY;
                                        ty.size = ty.members[m].size;
                                    } else {
                                        ty.tag = ty.members[m].tag;
                                        ty.size = ty.members[m].size;
                                        ty.base = ty.members[m].base;
                                        ty.member_count = 0;
                                    }
                                    found = true;
                                    break;
                                }
                            }
                        }
                        if (!found) {
                            size_t token_pos = c->lex.token_pos;
                            c->lex.token_pos = *pos - 1;
                            diag_report_error_at_token(c, "cannot take address of member '%s' in offset expression", mname);
                            c->lex.token_pos = token_pos;
                            break;
                        }
                    } else {
                        break;
                    }
                } else if (c->lex.tokens[*pos].type == TK_LBRACKET) {
                    (*pos)++;
                    int64_t idx = parse_equality(c, pos).i;
                    if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RBRACKET) (*pos)++;
                    size_t elem_sz = (ty.base && ty.base->size > 0) ? ty.base->size : (ty.size > 0 ? ty.size : 4);
                    total_offset += idx * (int64_t)elem_sz;
                    if (ty.base) ty = *ty.base;
                } else {
                    break;
                }
            }
            while (open_parens > 0 && *pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RPAREN) {
                (*pos)++;
                open_parens--;
            }
            return zc_cv_int(base_val + total_offset);
        }
        /* Address-of in CTFE / constant expression: &*p, &ident, &arr[idx] */
        *pos = save + 1;
        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_STAR) {
            (*pos)++;
            return parse_unary(c, pos);
        }
        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_IDENT) {
            const char *name = c->lex.tokens[*pos].str_val;
            ssize_t li = ctfe_find_local_idx(c, name);
            if (li >= 0) {
                (*pos)++;
                size_t idx = (size_t)li;
                uint32_t esz = (c->ctfe_local_elem_sizes && c->ctfe_local_elem_sizes[idx]) ? c->ctfe_local_elem_sizes[idx] : 4;
                uint8_t etag = (c->ctfe_local_elem_tags && c->ctfe_local_elem_tags[idx]) ? c->ctfe_local_elem_tags[idx] : TYPE_INT32;
                ZCConstVal base_ptr;
                if (c->ctfe_local_kinds[idx] == (uint8_t)ZC_CV_PTR) {
                    base_ptr = zc_cv_ptr((uint8_t *)(uintptr_t)c->ctfe_local_values_i[idx], esz, etag);
                } else {
                    if (!c->ctfe_local_bufs[idx]) {
                        c->ctfe_local_bufs[idx] = (uint8_t *)calloc(1, 8);
                        ZCConstVal cur = zc_cv_int(0);
                        cur.kind = (ZCConstValKind)c->ctfe_local_kinds[idx];
                        cur.i = c->ctfe_local_values_i[idx];
                        cur.r = c->ctfe_local_values_r[idx];
                        zc_cv_store(zc_cv_ptr(c->ctfe_local_bufs[idx], esz, etag), 0, cur);
                    }
                    base_ptr = zc_cv_ptr(c->ctfe_local_bufs[idx], esz, etag);
                }
                if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LBRACKET) {
                    (*pos)++;
                    ZCConstVal sub = parse_conditional(c, pos);
                    if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RBRACKET) (*pos)++;
                    return zc_cv_add(base_ptr, sub);
                }
                return base_ptr;
            }
            ssize_t pi = ctfe_find_param_idx(c, name);
            if (pi >= 0) {
                (*pos)++;
                size_t pidx = (size_t)pi;
                ZCConstVal base_ptr;
                if (c->ctfe_param_kinds[pidx] == (uint8_t)ZC_CV_PTR) {
                    base_ptr = ctfe_read_param(c, pidx);
                } else if (c->ctfe_param_kinds[pidx] == (uint8_t)ZC_CV_FLOAT) {
                    base_ptr = zc_cv_ptr((uint8_t *)&c->ctfe_param_values_r[pidx], 8, TYPE_DOUBLE);
                } else {
                    base_ptr = zc_cv_ptr((uint8_t *)&c->ctfe_param_values_i[pidx], 8, TYPE_INT64);
                }
                if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LBRACKET) {
                    (*pos)++;
                    ZCConstVal sub = parse_conditional(c, pos);
                    if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RBRACKET) (*pos)++;
                    return zc_cv_add(base_ptr, sub);
                }
                return base_ptr;
            }
            ZeroCCGlobalVar *gv = find_global_var(c, name);
            if (gv && gv->size > 0) {
                (*pos)++;
                ZeroCCType ty = gv->type;
                ZeroCCType et = (ty.tag == TYPE_ARRAY && ty.base) ? *ty.base : ty;
                uint32_t esz = (et.size > 0) ? (uint32_t)et.size : 4;
                uint8_t etag = (uint8_t)et.tag;
                uint8_t *ptr = (c->out.data_section.data && gv->data_offset + gv->size <= c->out.data_section.length)
                               ? (uint8_t *)c->out.data_section.data + gv->data_offset
                               : (uint8_t *)(uintptr_t)(0x10000000ULL + gv->data_offset);
                ZCConstVal base_ptr = zc_cv_ptr(ptr, esz, etag);
                while (*pos < c->lex.token_count) {
                    if (c->lex.tokens[*pos].type == TK_ARROW || c->lex.tokens[*pos].type == TK_DOT) {
                        (*pos)++;
                        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_IDENT) {
                            const char *mname = c->lex.tokens[*pos].str_val;
                            (*pos)++;
                            bool found = false;
                            if (ty.tag == TYPE_PTR && ty.base) ty = *ty.base;
                            if (ty.tag == TYPE_STRUCT || ty.tag == TYPE_UNION) {
                                for (size_t m = 0; m < ty.member_count; m++) {
                                    if (strcmp(ty.members[m].name, mname) == 0) {
                                        base_ptr = zc_cv_add(base_ptr, zc_cv_int((int64_t)ty.members[m].offset));
                                        if (ty.members[m].base && (ty.members[m].tag == TYPE_STRUCT || ty.members[m].tag == TYPE_UNION)) {
                                            ty = *ty.members[m].base;
                                        } else if (ty.members[m].base && ty.members[m].tag == TYPE_ARRAY) {
                                            ty.base = ty.members[m].base;
                                            ty.tag = TYPE_ARRAY;
                                            ty.size = ty.members[m].size;
                                        } else {
                                            ty.tag = ty.members[m].tag;
                                            ty.size = ty.members[m].size;
                                            ty.base = ty.members[m].base;
                                            ty.member_count = 0;
                                        }
                                        base_ptr.ptr_elem_size = (ty.size > 0) ? (uint32_t)ty.size : 1;
                                        base_ptr.ptr_elem_tag = (uint8_t)ty.tag;
                                        found = true;
                                        break;
                                    }
                                }
                            }
                            if (!found) break;
                        } else {
                            break;
                        }
                    } else if (c->lex.tokens[*pos].type == TK_LBRACKET) {
                        (*pos)++;
                        int64_t idx = parse_equality(c, pos).i;
                        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RBRACKET) (*pos)++;
                        size_t elem_sz = (ty.base && ty.base->size > 0) ? ty.base->size : (ty.size > 0 ? ty.size : 1);
                        base_ptr = zc_cv_add(base_ptr, zc_cv_int(idx * (int64_t)elem_sz));
                        if (ty.base) ty = *ty.base;
                        base_ptr.ptr_elem_size = (ty.size > 0) ? (uint32_t)ty.size : 1;
                        base_ptr.ptr_elem_tag = (uint8_t)ty.tag;
                    } else {
                        break;
                    }
                }
                return base_ptr;
            }
        }
        /* Fallback if not an address pattern: restore *pos */
        *pos = save;
    }
    if (t == TK_IDENT && *pos + 1 < c->lex.token_count &&
        ctfe_is_assign_op(c->lex.tokens[*pos + 1].type)) {
        const char *id_name = c->lex.tokens[*pos].str_val;
        ssize_t li = ctfe_find_local_idx(c, id_name);
        ssize_t pi = (li < 0) ? ctfe_find_param_idx(c, id_name) : -1;
        if (li >= 0 || pi >= 0) {
            ZeroCCTokType op = c->lex.tokens[*pos + 1].type;
            (*pos) += 2;
            ZCConstVal cur = (li >= 0) ? ctfe_read_local(c, (size_t)li)
                                       : ctfe_read_param(c, (size_t)pi);
            ZCConstVal rhs = parse_conditional(c, pos);
            ZCConstVal new_v = ctfe_apply_assign_op(op, cur, rhs);
            if (li >= 0) ctfe_write_local(c, (size_t)li, new_v);
            else ctfe_write_param(c, (size_t)pi, new_v);
            return new_v;
        }
    }
    return parse_postfix(c, pos);
}

int64_t zero_cc_eval_builtin_offsetof(ZeroCCCompiler *c, size_t *pos)
{
    (*pos)++; /* consume __builtin_offsetof */
    if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LPAREN) {
        (*pos)++; /* consume '(' */
    }
    ZeroCCType ty = zero_cc_parse_type_name_at_pos(c, pos);
    if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_COMMA) {
        (*pos)++; /* consume ',' */
    }

    int64_t total_offset = 0;
    while (*pos < c->lex.token_count && c->lex.tokens[*pos].type != TK_RPAREN) {
        if (c->lex.tokens[*pos].type == TK_DOT) (*pos)++;
        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_IDENT) {
            const char *mname = c->lex.tokens[*pos].str_val;
            (*pos)++;
            bool found = false;
            if (ty.tag == TYPE_STRUCT || ty.tag == TYPE_UNION) {
                for (size_t m = 0; m < ty.member_count; m++) {
                    if (strcmp(ty.members[m].name, mname) == 0) {
                        total_offset += (int64_t)ty.members[m].offset;
                        if (ty.members[m].base && (ty.members[m].tag == TYPE_STRUCT || ty.members[m].tag == TYPE_UNION)) {
                            ty = *ty.members[m].base;
                        } else if (ty.members[m].base && ty.members[m].tag == TYPE_ARRAY) {
                            ty.base = ty.members[m].base;
                            ty.tag = TYPE_ARRAY;
                            ty.size = ty.members[m].size;
                        } else {
                            ty.tag = ty.members[m].tag;
                            ty.size = ty.members[m].size;
                            ty.base = ty.members[m].base;
                            ty.member_count = 0;
                        }
                        found = true;
                        break;
                    }
                }
            }
            if (!found) break;
        } else if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LBRACKET) {
            (*pos)++; /* consume '[' */
            if (!zc_typedef_dim_is_const(c, *pos)) {
                diag_report_error_at_token(c, "variable index in offsetof is not supported");
                return 0;
            }
            int64_t idx = parse_equality(c, pos).i;
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RBRACKET) {
                (*pos)++; /* consume ']' */
            }
            size_t elem_sz = (ty.base && ty.base->size > 0) ? ty.base->size : (ty.size > 0 ? ty.size : 4);
            total_offset += idx * (int64_t)elem_sz;
            if (ty.base) ty = *ty.base;
        } else {
            break;
        }
    }

    if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RPAREN) {
        (*pos)++; /* consume ')' */
    }
    return total_offset;
}

/* Sprint 68: the value of an already-initialized scalar global, read back
 * from the data section (its bytes were emitted when the global was
 * declared).  Constant expressions may reference earlier globals:
 * `const char a = 0x42; ... double b = (double) a;` (c-torture compile/
 * pr83222).  Returns false if the identifier is not a readable scalar
 * global (non-scalar types, externs without storage, not yet emitted). */
bool zc_const_global_scalar(ZeroCCCompiler *c, const char *name,
                                          bool *out_is_float,
                                          int64_t *out_i, double *out_d) {
    ZeroCCGlobalVar *gv = find_global_var(c, name);
    if (!gv || gv->size == 0) return false;
    if (gv->data_offset + gv->size > c->out.data_section.length) return false;
    ZeroCCType t = gv->type;
    if (t.tag == TYPE_ARRAY && t.base) t = *t.base;
    if (t.tag == TYPE_PTR || t.tag == TYPE_STRUCT || t.tag == TYPE_UNION) return false;
    if (t.is_func || t.is_func_ptr) return false;
    const uint8_t *p = (const uint8_t *)c->out.data_section.data + gv->data_offset;
    uint64_t bits = 0;
    size_t sz = (t.size > 0 && t.size <= 8) ? t.size : 8;
    for (size_t i = 0; i < sz; i++) bits |= (uint64_t)p[i] << (8 * i);
    bool is_fl = (t.tag == TYPE_FLOAT || t.tag == TYPE_DOUBLE);
    if (out_is_float) *out_is_float = is_fl;
    if (is_fl) {
        double d_val;
        if (t.tag == TYPE_FLOAT) {
            float f;
            memcpy(&f, &bits, 4);
            d_val = f;
        } else {
            memcpy(&d_val, &bits, 8);
        }
        if (out_d) *out_d = d_val;
        if (out_i) *out_i = 0;
    } else if (t.tag == TYPE_UINT8 || t.tag == TYPE_UINT16 ||
               t.tag == TYPE_UINT32 || t.tag == TYPE_UINT64) {
        if (out_i) *out_i = (int64_t)bits;
        if (out_d) *out_d = (double)(uint64_t)bits;
    } else {
        /* Sign-extend from the stored width. */
        int64_t sv = (int64_t)bits;
        int64_t ext = (sv << (64 - sz * 8)) >> (64 - sz * 8);
        if (out_i) *out_i = ext;
        if (out_d) *out_d = (double)ext;
    }
    return true;
}

/* C99 6.4.4.1: only a hex/octal/binary constant may take an unsigned type
 * without a U suffix. */
static uint8_t zc_literal_tag(ZeroCCCompiler *c, uint8_t suf, int64_t val, bool nondec) {
    uint8_t tag = (uint8_t)zc_type_integer_literal(c, suf, val).tag;
    if (suf & 1) return tag;
    if (val < 0) return TYPE_UINT64;
    bool narrow_long = !(suf & 4) && (!(suf & 2) || zc_target_is_32bit(c));
    if (narrow_long && val > INT32_MAX && val <= (int64_t)UINT32_MAX)
        return nondec ? TYPE_UINT32 : TYPE_INT64;
    return tag;
}

/* An enumerator is an int unless its value needs a wider type. */
static ZCConstVal zc_enumerator_value(int64_t value) {
    ZCConstVal v = zc_cv_int(value);
    v.int_tag = value >= INT32_MIN && value <= INT32_MAX ? TYPE_INT32 :
                value > 0 && value <= (int64_t)UINT32_MAX ? TYPE_UINT32 :
                value > 0 ? TYPE_UINT64 : TYPE_INT64;
    v.signed_ = v.int_tag == TYPE_INT32 || v.int_tag == TYPE_INT64;
    return v;
}

ZCConstVal parse_primary(ZeroCCCompiler *c, size_t *pos)
{
    ZeroCCTokType t = c->lex.tokens[*pos].type;
    if (t == TK_NUM) {
        int64_t val = c->lex.tokens[*pos].num_val;
        uint8_t suf = c->lex.tokens[*pos].int_suffix;
        bool nondec = c->lex.tokens[*pos].int_nondecimal;
        (*pos)++;
        if ((suf & 8) != 0) return zc_cv_complex(0.0, (double)val);
        {
            ZCConstVal v = zc_cv_int(val);
            /* U suffix, or a wrapped hex/octal literal past INT64_MAX
             * (its C type is unsigned long): unsigned operand. */
            v.signed_ = !((suf & 0x1) != 0 || val < 0);
            if (!(suf & (16 | 8))) {
                v.int_tag = zc_literal_tag(c, suf, val, nondec);
                v.signed_ = v.int_tag == TYPE_INT32 || v.int_tag == TYPE_INT64;
            }
            return v;
        }
    }
    if (t == TK_FLOAT) {
        double val = c->lex.tokens[*pos].float_val;
        uint8_t suf = c->lex.tokens[*pos].int_suffix;
        (*pos)++;
        if ((suf & 8) != 0) return zc_cv_complex(0.0, val);
        return zc_cv_float(val);
    }
    if (t == TK_CHAR_LIT) {
        ZCConstVal v = zc_cv_int(c->lex.tokens[*pos].num_val);
        v.int_tag = (c->lex.tokens[*pos].int_suffix & 1) ? TYPE_UINT32 : TYPE_INT32;
        (*pos)++;
        return v;
    }
    if (t == TK_TRUE) {
        (*pos)++;
        return zc_cv_int(1);
    }
    if (t == TK_FALSE) {
        (*pos)++;
        return zc_cv_int(0);
    }
    if (t == TK_NULLPTR) {
        (*pos)++;
        return zc_cv_ptr(NULL, 1, TYPE_INT8);
    }
    if (t == TK_GENERIC) {
        size_t sel_pos = 0, end_pos = 0;
        if (zero_cc_generic_select_span(c, pos, &sel_pos, &end_pos)) {
            ZCConstVal gv = parse_conditional(c, &sel_pos);
            *pos = end_pos;
            return gv;
        }
        return zc_cv_int(0);
    }
    if (t == TK_STRING) {
        const char *first = c->lex.tokens[*pos].str_val;
        (*pos)++;
        if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_STRING) {
            size_t cap = strlen(first) + 64;
            char *buf = (char *)malloc(cap);
            size_t len = strlen(first);
            memcpy(buf, first, len);
            while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_STRING) {
                const char *part = c->lex.tokens[*pos].str_val;
                size_t plen = strlen(part);
                if (len + plen + 1 > cap) {
                    cap = (len + plen + 1) * 2;
                    buf = (char *)realloc(buf, cap);
                }
                memcpy(buf + len, part, plen);
                len += plen;
                (*pos)++;
            }
            buf[len] = '\0';
            const char *interned = zero_cc_intern_string(c, buf);
            free(buf);
            return zc_cv_ptr((uint8_t *)(uintptr_t)interned, 1, TYPE_INT8);
        }
        const char *interned = zero_cc_intern_string(c, first);
        return zc_cv_ptr((uint8_t *)(uintptr_t)interned, 1, TYPE_INT8);
    }
    if (t == TK_IDENT) {
        /* FP special constants: NAN/INFINITY expand to these builtins,
         * and a static _Bool/int initializer from them must fold here
         * (the FP scalar evaluator already knows them). */
        {
            const char *nm = c->lex.tokens[*pos].str_val;
            bool is_nan = strcmp(nm, "__builtin_nan") == 0 ||
                          strcmp(nm, "__builtin_nanf") == 0 ||
                          strcmp(nm, "__builtin_nanl") == 0 ||
                          strcmp(nm, "__builtin_nans") == 0 ||
                          strcmp(nm, "__builtin_nansf") == 0 ||
                          strcmp(nm, "__builtin_nansl") == 0;
            bool is_inf = strcmp(nm, "__builtin_inf") == 0 ||
                          strcmp(nm, "__builtin_inff") == 0 ||
                          strcmp(nm, "__builtin_infl") == 0;
            if (is_nan || is_inf) {
                (*pos)++;
                if (*pos < c->lex.token_count &&
                    c->lex.tokens[*pos].type == TK_LPAREN) {
                    int pd = 1;
                    (*pos)++;
                    while (*pos < c->lex.token_count && pd > 0) {
                        if (c->lex.tokens[*pos].type == TK_LPAREN) pd++;
                        else if (c->lex.tokens[*pos].type == TK_RPAREN) pd--;
                        (*pos)++;
                    }
                }
                uint64_t fpbits = is_nan ? 0x7FF8000000000000ULL
                                         : 0x7FF0000000000000ULL;
                double dv;
                memcpy(&dv, &fpbits, sizeof(dv));
                return zc_cv_float(dv);
            }
        }
        if (strcmp(c->lex.tokens[*pos].str_val, "__builtin_offsetof") == 0) {
            return zc_cv_int(zero_cc_eval_builtin_offsetof(c, pos));
        }
        if (strcmp(c->lex.tokens[*pos].str_val, "__builtin_constant_p") == 0) {
            /* GCC extension: 1 if the argument is a constant expression
             * (C99 6.6: literals, enum constants, sizeof/alignof, NULL,
             * true/false, and arithmetic on those) and 0 for anything else
             * (plain identifiers, calls, addresses, side effects).
             * pr61159: `typedef char check[2*!__builtin_constant_p(x)-1];`.
             * Skip the argument (balanced parens), then probe it: any
             * non-enum identifier or call-like token makes it non-constant. */
            (*pos)++;
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LPAREN) (*pos)++;
            size_t a0 = *pos, a1 = *pos;
            (void)a0;
            int pd = 0;
            bool const_ok = true;
            while (a1 < c->lex.token_count) {
                ZeroCCTokType at = c->lex.tokens[a1].type;
                if (at == TK_LPAREN) pd++;
                else if (at == TK_RPAREN) {
                    if (pd == 0) break;
                    pd--;
                } else if (at == TK_COMMA && pd == 0) {
                    break;
                } else if (at == TK_IDENT && pd == 0) {
                    const char *an = c->lex.tokens[a1].str_val;
                    if (strcmp(an, "true") != 0 && strcmp(an, "false") != 0 &&
                        strcmp(an, "NULL") != 0 && strcmp(an, "nullptr") != 0 &&
                        !zero_cc_find_enum_const(c, an) &&
                        strcmp(an, "__alignof__") != 0 &&
                        strcmp(an, "__builtin_offsetof") != 0) {
                        const_ok = false;
                    }
                }
                a1++;
            }
            /* Skip past the argument for the caller (to matching ')'). */
            *pos = a1;
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
            return zc_cv_int(const_ok ? 1 : 0);
        }
        if (strcmp(c->lex.tokens[*pos].str_val, "__builtin_types_compatible_p") == 0) {
            (*pos)++;
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LPAREN) (*pos)++;
            ZeroCCType t1 = zero_cc_parse_type_name_at_pos(c, pos);
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_COMMA) (*pos)++;
            ZeroCCType t2 = zero_cc_parse_type_name_at_pos(c, pos);
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
            bool compat = zero_cc_types_compatible_builtin(t1, t2);
            return zc_cv_int(compat ? 1 : 0);
        }
        if (strcmp(c->lex.tokens[*pos].str_val, "__builtin_classify_type") == 0) {
            (*pos)++;
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LPAREN) (*pos)++;
            ZeroCCType ct = zero_cc_type_of_equality(c, pos);
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
            return zc_cv_int(zc_classify_type(&ct));
        }
        if (strcmp(c->lex.tokens[*pos].str_val, "__builtin_choose_expr") == 0) {
            /* GCC extension: __builtin_choose_expr(cond, a, b) picks a or b
             * at compile time from the constant cond (pr19449: `int z =
             * __builtin_choose_expr (!__builtin_constant_p (y), 3, 4);`).
             * Evaluate all three arguments (each must be constant in this
             * context) and select. */
            (*pos)++;
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LPAREN) (*pos)++;
            ZCConstVal cond = parse_conditional(c, pos);
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_COMMA) (*pos)++;
            ZCConstVal a = parse_conditional(c, pos);
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_COMMA) (*pos)++;
            ZCConstVal b = parse_conditional(c, pos);
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
            return zc_cv_is_true(cond) ? a : b;
        }
        if (strcmp(c->lex.tokens[*pos].str_val, "__alignof__") == 0 ||
            strcmp(c->lex.tokens[*pos].str_val, "__alignof") == 0) {
            /* C99 6.5.3.4: __alignof__(E) = alignment of E's type.
             * E may be a type name (`__alignof__(int)`). */
            (*pos)++;
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LPAREN) (*pos)++;
            ZeroCCType aty;
            if (zero_cc_tok_is_type_start(c, *pos)) {
                aty = zero_cc_parse_type_name_at_pos(c, pos);
            } else {
                /* A function-name operand uses the function's
                 * __attribute__((aligned(N))) (c-torture execute/align-3). */
                ZeroCCFunction *aln_fn = NULL;
                if (c->lex.tokens[*pos].type == TK_IDENT) {
                    aln_fn = zero_cc_find_function(c, c->lex.tokens[*pos].str_val);
                }
                aty = zero_cc_type_of_equality(c, pos);
                if (aln_fn && aln_fn->align > 0) return zc_cv_int((int64_t)aln_fn->align);
            }
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
            return zc_cv_int((int64_t)(aty.align > 0 ? aty.align : 8));
        }
        if (strcmp(c->lex.tokens[*pos].str_val, "NULL") == 0) {
            (*pos)++;
            return zc_cv_ptr(NULL, 1, TYPE_INT8);
        }
        /* Enum constants are valid in constant expressions (C99 6.6). */
        const ZeroCCEnumConst *ec = zero_cc_find_enum_const(c, c->lex.tokens[*pos].str_val);
        if (ec) {
            (*pos)++;
            return zc_enumerator_value(ec->value);
        }

        /* C23 constexpr: local variable or parameter reference during CTFE.
         * Locals in the current function call frame shadow parameters, and
         * both shadow file-scope globals. */
        {
            const char *id_name = c->lex.tokens[*pos].str_val;
            ssize_t li = ctfe_find_local_idx(c, id_name);
            ssize_t pi = (li < 0) ? ctfe_find_param_idx(c, id_name) : -1;
            if (li >= 0 || pi >= 0) {
                (*pos)++;
                ZCConstVal cur = (li >= 0) ? ctfe_read_local(c, (size_t)li)
                                           : ctfe_read_param(c, (size_t)pi);
                if (*pos < c->lex.token_count &&
                    (c->lex.tokens[*pos].type == TK_INC || c->lex.tokens[*pos].type == TK_DEC)) {
                    bool is_inc = (c->lex.tokens[*pos].type == TK_INC);
                    (*pos)++;
                    ZCConstVal new_v = is_inc ? zc_cv_add(cur, zc_cv_int(1))
                                              : zc_cv_sub(cur, zc_cv_int(1));
                    if (li >= 0) ctfe_write_local(c, (size_t)li, new_v);
                    else ctfe_write_param(c, (size_t)pi, new_v);
                    return cur;
                }
                return cur;
            }
        }

        /* Global array or pointer variable in constant / CTFE expressions. */
        {
            ZeroCCGlobalVar *gv = find_global_var(c, c->lex.tokens[*pos].str_val);
            if (gv && gv->type.tag == TYPE_ARRAY && gv->size > 0 &&
                gv->data_offset + gv->size <= c->out.data_section.length) {
                (*pos)++;
                ZeroCCType et = gv->type.base ? *gv->type.base : zero_cc_type_int();
                uint32_t esz = (et.size > 0) ? (uint32_t)et.size : 4;
                return zc_cv_ptr((uint8_t *)c->out.data_section.data + gv->data_offset,
                                 esz, (uint8_t)et.tag);
            }
            if (gv && gv->type.tag == TYPE_PTR && gv->size == 8 &&
                gv->data_offset + 8 <= c->out.data_section.length) {
                ZeroCCType et = gv->type.base ? *gv->type.base : zero_cc_type_plain_char(c);
                uint32_t esz = (et.size > 0) ? (uint32_t)et.size : 1;
                uint8_t *target = NULL;
                for (size_t ri = 0; ri < c->out.data_reloc_count; ri++) {
                    if (c->out.data_relocs[ri].data_patch_offset == gv->data_offset) {
                        if (c->out.data_relocs[ri].target_kind == 0 &&
                            c->out.data_relocs[ri].rodata_offset < c->out.rodata_section.length) {
                            target = (uint8_t *)c->out.rodata_section.data +
                                     c->out.data_relocs[ri].rodata_offset +
                                     c->out.data_relocs[ri].target_data_offset;
                        } else if (c->out.data_relocs[ri].target_kind == 1 &&
                                   c->out.data_relocs[ri].target_data_offset <= c->out.data_section.length) {
                            target = (uint8_t *)c->out.data_section.data +
                                     c->out.data_relocs[ri].target_data_offset;
                        }
                        break;
                    }
                }
                if (target) {
                    (*pos)++;
                    return zc_cv_ptr(target, esz, (uint8_t)et.tag);
                }
            }
        }

        /* An earlier global's value (object constants in constant
         * expressions, e.g. `const char a = 0x42; ... (double) a`). */
        {
            bool g_is_f = false;
            int64_t g_i = 0;
            double g_d = 0.0;
            if (zc_const_global_scalar(c, c->lex.tokens[*pos].str_val, &g_is_f, &g_i, &g_d)) {
                (*pos)++;
                return g_is_f ? zc_cv_float(g_d) : zc_cv_int(g_i);
            }
        }

        /* C23 constexpr function call: f(args) where f is a constexpr
         * function.  Evaluate arguments as constant expressions, bind them
         * to the function's parameters, and evaluate the function body. */
        if (*pos + 1 < c->lex.token_count && c->lex.tokens[*pos + 1].type == TK_LPAREN) {
            ZeroCCFunction *fn = zero_cc_find_function(c, c->lex.tokens[*pos].str_val);
            if (fn && fn->is_constexpr &&
                fn->constexpr_body_start > 0 && fn->constexpr_body_end > fn->constexpr_body_start) {
                return ctfe_eval_call(c, fn, pos);
            }
        }

        /* Unknown identifier (e.g. an extern with no initializer value):
         * consume it and yield 0 so the caller's stream stays in sync
         * (c-torture compile/limits-externdecl: `(char *) X00000` inside a
         * brace initializer). */
        (*pos)++;
        return zc_cv_int(0);
    }
    if (t == TK_LPAREN) {
        /* Collapse PURE paren runs iteratively (c-torture compile/
         * limits-exprparen: 10^4 recursive frame sets = stack overflow).
         * Purity by matching: closes must be consecutive, else the run
         * wraps operators (`( (x) - 4 )`) -> recursive path. */
        size_t k = 0;
        while (*pos + k + 1 < c->lex.token_count && c->lex.tokens[*pos + k].type == TK_LPAREN &&
               !zero_cc_tok_is_type_start(c, *pos + k + 1)) k++;
        if (k > 1) {
            size_t m0 = (size_t)-1, m_in = (size_t)-1;
            int d = 0;
            for (size_t p = *pos; p < c->lex.token_count; p++) {
                if (c->lex.tokens[p].type == TK_LPAREN) d++;
                else if (c->lex.tokens[p].type == TK_RPAREN) { if (d == (int)k && m_in == (size_t)-1) m_in = p; if (--d == 0) { m0 = p; break; } }
            }
            bool pure = (m0 != (size_t)-1 && m0 >= *pos + 2 * k - 1 && m0 == m_in + k - 1); /* `((a)+(b))` is not pure */
            for (size_t j = 0; pure && j < k; j++)
                if (c->lex.tokens[m0 - j].type != TK_RPAREN) pure = false;
            if (pure) {
                *pos += k;
                ZCConstVal val = parse_conditional(c, pos);
                while (k-- > 0 && *pos < c->lex.token_count &&
                       c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
                return val;
            }
        }
        (*pos)++;
        if (zero_cc_tok_is_type_start(c, *pos)) {
            ZeroCCType cast_ty = zero_cc_parse_type_name_at_pos(c, pos);
            /* Pointer cast: `(char *) expr` - consume the star run so the
             * `)` closes the cast (c-torture compile/limits-externdecl).
             * Without this the `*` was re-read as an indirection operator
             * and the brace-initializer element desynced. */
            while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_STAR) {
                cast_ty = zero_cc_type_ptr(&cast_ty);
                (*pos)++;
            }
            bool is_arr_lit = (cast_ty.tag == TYPE_ARRAY);
            int64_t arr_cnt = (is_arr_lit && cast_ty.base && cast_ty.base->size > 0)
                              ? (int64_t)(cast_ty.size / cast_ty.base->size) : -1;
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LBRACKET) {
                is_arr_lit = true;
                (*pos)++;
                if (*pos < c->lex.token_count && c->lex.tokens[*pos].type != TK_RBRACKET) {
                    arr_cnt = parse_conditional(c, pos).i;
                }
                if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RBRACKET) (*pos)++;
            }
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
            if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LBRACE) {
                /* Compound literal: `(const int[]){1, 2, 3}` or `(int[4]){1, 2}` */
                (*pos)++; /* consume '{' */
                ZeroCCType et = (cast_ty.tag == TYPE_ARRAY && cast_ty.base) ? *cast_ty.base : cast_ty;
                uint32_t esz = (et.size > 0) ? (uint32_t)et.size : 4;
                uint8_t etag = (uint8_t)et.tag;
                ZCConstVal elems[256];
                size_t ecnt = 0;
                while (*pos < c->lex.token_count && c->lex.tokens[*pos].type != TK_RBRACE) {
                    if (ecnt < 256) {
                        elems[ecnt++] = parse_conditional(c, pos);
                    } else {
                        (void)parse_conditional(c, pos);
                    }
                    if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_COMMA) (*pos)++;
                }
                if (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_RBRACE) (*pos)++;
                size_t total_elems = (arr_cnt > 0 && (size_t)arr_cnt > ecnt) ? (size_t)arr_cnt : (ecnt > 0 ? ecnt : 1);
                uint8_t *buf = (uint8_t *)arena_alloc(zero_cc_get_fn_arena(c), total_elems * esz);
                memset(buf, 0, total_elems * esz);
                ZCConstVal p = zc_cv_ptr(buf, esz, etag);
                for (size_t ei = 0; ei < ecnt; ei++) zc_cv_store(p, (int64_t)ei, elems[ei]);
                if (is_arr_lit) return p;
                return zc_cv_deref(p, 0);
            }
            ZCConstVal val = zc_cv_cast(parse_unary(c, pos), cast_ty);
            if (val.kind == ZC_CV_INT && !cast_ty.is_half && !cast_ty.is_bf16 &&
                cast_ty.tag >= TYPE_BOOL && cast_ty.tag <= TYPE_UINT64)
                val.int_tag = cast_ty.tag;
            return val;
        }
        ZCConstVal val = parse_conditional(c, pos);
        if (c->lex.tokens[*pos].type == TK_RPAREN) (*pos)++;
        return val;
    }
    /* Should not reach here for valid constant expression */
    return zc_cv_int(0);
}

int64_t zero_cc_eval_const_expr(ZeroCCCompiler *c)
{
    size_t pos = c->lex.token_pos;
    ZCConstVal result = parse_conditional(c, &pos);
    c->lex.token_pos = pos;
    return result.i;
}

/* Like zero_cc_eval_const_expr but returns the full value, so 128-bit
 * initializers can read the high half (Sprint 109). */
ZCConstVal zero_cc_eval_const_expr_val(ZeroCCCompiler *c)
{
    size_t pos = c->lex.token_pos;
    ZCConstVal result = parse_conditional(c, &pos);
    c->lex.token_pos = pos;
    return result;
}

/* Probe whether the array dimension starting at token index `start` (up
 * to the matching ']') is a constant expression.  Used to split plain
 * arrays/typedefs from VLA forms: an identifier that is not an enum
 * constant / const global / true / false / NULL makes the dimension
 * runtime - except the constant-constructing operators (sizeof,
 * __alignof__, offsetof, ...), whose operands (types or expressions)
 * are constant by definition and are skipped.  A false "VLA" verdict on
 * a constant is harmless for typedefs (the size expression evaluates to
 * the same value at runtime) but changes layout for struct members, so
 * keep the sizeof/alignof/offsetof special-casing. */
bool zc_typedef_dim_is_const(ZeroCCCompiler *c, size_t start) {
    size_t p = start;
    int pd = 0;
    while (p < c->lex.token_count) {
        ZeroCCTokType t = c->lex.tokens[p].type;
        if (t == TK_LPAREN) {
            /* A bare integer typedef in a cast is a type, not a value.
             * Skip only the type group; still scan the operand for VLAs. */
            if (p + 3 < c->lex.token_count &&
                c->lex.tokens[p + 1].type == TK_IDENT &&
                c->lex.tokens[p + 2].type == TK_RPAREN &&
                c->lex.tokens[p + 3].type != TK_LBRACE) {
                const char *name = c->lex.tokens[p + 1].str_val;
                ZeroCCType *type = zero_cc_find_typedef(c, name);
                if (type && zero_cc_type_is_integer(type) && !zero_cc_find_local(c, name)) {
                    p += 3;
                    continue;
                }
            }
            pd++;
        } else if (t == TK_RPAREN) {
            if (pd == 0) break;
            pd--;
        } else if (t == TK_RBRACKET && pd == 0) {
            break;
        } else if (t == TK_SIZEOF) {
            /* sizeof operand is constant by definition - skip a balanced
             * paren group or a bare type name. */
            p++;
            if (p < c->lex.token_count && c->lex.tokens[p].type == TK_LPAREN) {
                int d2 = 0;
                do {
                    if (c->lex.tokens[p].type == TK_LPAREN) d2++;
                    else if (c->lex.tokens[p].type == TK_RPAREN) d2--;
                    p++;
                } while (p < c->lex.token_count && d2 > 0);
                continue;
            }
            if (p < c->lex.token_count && c->lex.tokens[p].type == TK_IDENT) p++;
            continue;
        } else if (t == TK_IDENT) {
            const char *nm = c->lex.tokens[p].str_val;
            /* Constant-constructing operator: skip its operand (balanced
             * parens, or a bare type name) - the result is a constant. */
            bool is_cst_op = (strcmp(nm, "sizeof") == 0 ||
                              strcmp(nm, "__alignof__") == 0 ||
                              strcmp(nm, "__alignof") == 0 ||
                              strcmp(nm, "offsetof") == 0 ||
                              strcmp(nm, "__builtin_offsetof") == 0);
            if (is_cst_op) {
                p++;
                if (p < c->lex.token_count && c->lex.tokens[p].type == TK_LPAREN) {
                    int d2 = 0;
                    do {
                        if (c->lex.tokens[p].type == TK_LPAREN) d2++;
                        else if (c->lex.tokens[p].type == TK_RPAREN) d2--;
                        p++;
                    } while (p < c->lex.token_count && d2 > 0);
                    continue;
                }
                if (p < c->lex.token_count && c->lex.tokens[p].type == TK_IDENT) { p++; continue; }
                continue;
            }
            bool call_like = (p + 1 < c->lex.token_count &&
                              c->lex.tokens[p + 1].type == TK_LPAREN);
            if (call_like) {
                ZeroCCFunction *fn = zero_cc_find_function(c, nm);
                if (fn && fn->is_constexpr) {
                    p++;
                    continue;
                }
                return false;
            }
            ZeroCCGlobalVar *gv = find_global_var(c, nm);
            bool known = (strcmp(nm, "true") == 0 || strcmp(nm, "false") == 0 ||
                          strcmp(nm, "NULL") == 0 || strcmp(nm, "nullptr") == 0 ||
                          strcmp(nm, "__alignof__") == 0 ||
                          zero_cc_find_enum_const(c, nm) != NULL ||
                          zc_const_global_scalar(c, nm, NULL, NULL, NULL) ||
                          (gv && (gv->type.tag == TYPE_ARRAY || gv->type.tag == TYPE_PTR)));
            if (!known) return false;
        }
        p++;
    }
    return true;
}

