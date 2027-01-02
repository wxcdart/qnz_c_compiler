/* AST Parsing - local declarations (block-scope decls, aggregate
 * initializers, VLA handling, K&R nested parameter reparse)
 *
 * Sprint 114 (Tier B): converted from decl_local.h to this translation
 * unit. The header now only declares zero_cc_parse_local_decl (the single
 * cross-file entry point, called from ast_stmt.h in the parser.c TU);
 * every other function here is TU-local to this file, with the shared
 * static-inline helpers (type parsing, const eval, brace-init common
 * code, declarator stack) pulled in via the includes below - the same
 * single-TU pattern the parser headers always used. */

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "zero_cc/types/types.h"
#include "zero_cc/isa/tramp_stub.h"
#include "zero_cc/isa/x86/x86_tramp_pool.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/parser/parser.h"
#include "zero_cc/parser/cleanup.h"
#include "zero_cc/types/type_info.h"
#include "zero_cc/semantic/decl.h"
#include "zero_cc/parser/atomic_spec.h"
/* BEFORE definitions.h: pulls in init_common.h (zero_cc_eval_const_expr_float,
 * zc_measure_fam_init_bytes, zero_cc_emit_brace_init_global) and ast_expr.h's
 * parse_expr_ast_internal forward declaration, all of which definitions.h
 * calls. Mirrors the historical parser.c TU ordering (ast_expr.h at the top). */
#include "zero_cc/parser/ast_expr.h"
#include "zero_cc/parser/definitions.h"
#include "zero_cc/parser/decl_local.h"
#include "zero_cc/parser/init_common.h"
#include "zero_cc/parser/zero_cc_declarator_stack.h"
#include "zero_cc/parser/decl_gnu_auto.h"

int64_t decl_align_spec = 0;

/* Sprint 750: nested user params come from TypeInfo; reattach struct
 * members so the function table carries the same HFA layout ordinary
 * functions have (direct caller and callee group placement). */
static ZeroCCType zc_nested_param_type(ZeroCCCompiler *c, TypeInfo *ti) {
    ZeroCCType t = ti ? typeinfo_to_zero_cc_type(ti) : zero_cc_type_int();
    zero_cc_reattach_struct_members(c, &t);
    return t;
}
/* K&R parameter-declaration parser - defined in zero_cc_declarator_stack.h
 * (included above); reused by the nested K&R path below. */
static int zero_cc_parse_kr_decl(ZeroCCCompiler *c, const char **out_names, ZeroCCType *out_types, int max);

bool zero_cc_parse_local_decl(ZeroCCCompiler *c,  /* Sprint 114: defined in decl_local.c, called from ast_stmt.h (parser.c TU) */
                                            ZeroCCASTArena *arena,
                                            SemContext *ctx,
                                            uint32_t line,
                                            uint32_t col,
                                            ASTRef *out_ref)
{
    if (!c || !arena || c->lex.token_pos >= c->lex.token_count) return false;
    zc_rewrite_storage_auto(c, false);
    if (zc_parse_gnu_auto_decl(c, arena, ctx, line, col, out_ref)) return true;
    size_t decl_save_pos = c->lex.token_pos;
    ZeroCCTokType t = c->lex.tokens[c->lex.token_pos].type;
    if (t == TK_LABEL) return zero_cc_parse_local_labels(c, arena, ctx, line, col, out_ref);
    /* Variable Declaration or Typedef Declaration */
    skip_c23_attributes(c);
    zc_atomic_after_aggregate(c, false);
    const char *cleanup_default = NULL; c->pend.ms_abi = 0; c->pend.a32_pcs = 0; /* per declaration */
    zero_cc_parse_cleanup_attr(c, &cleanup_default);
    /* Parse alignment, storage specifiers & type qualifiers */
    bool is_const = false, is_constexpr = false;
    bool is_volatile = false;
    bool is_auto = false;           /* C23 `auto`: type deduced from initializer */
    bool is_atomic = false;
    bool is_static_local = false;   /* Sprint 37: block-scope `static` */
    bool is_extern = false;
    bool is_register = false;
    bool is_thread_local = false;
    size_t c11_align_spec = 0;      /* C11 `_Alignas(N)` - align only, no size change */

    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_ALIGNAS ||
            c->lex.tokens[c->lex.token_pos].type == TK_CONSTEXPR ||
            c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
            c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
            c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT ||
            c->lex.tokens[c->lex.token_pos].type == TK_STATIC ||
            c->lex.tokens[c->lex.token_pos].type == TK_EXTERN ||
            c->lex.tokens[c->lex.token_pos].type == TK_THREAD_LOCAL ||
            c->lex.tokens[c->lex.token_pos].type == TK_REGISTER ||
            c->lex.tokens[c->lex.token_pos].type == TK_INLINE ||
            c->lex.tokens[c->lex.token_pos].type == TK_AUTO)) {
        if (c->lex.tokens[c->lex.token_pos].type == TK_CONST || c->lex.tokens[c->lex.token_pos].type == TK_CONSTEXPR) {
            is_constexpr |= c->lex.tokens[c->lex.token_pos].type == TK_CONSTEXPR, is_const = true;
            c->lex.token_pos++;
        } else if (c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) {
            is_volatile = true;
            c->lex.token_pos++;
        } else if (c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT) {
            c->lex.token_pos++;
        } else if (c->lex.tokens[c->lex.token_pos].type == TK_ALIGNAS) {
            c->lex.token_pos++;
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                c->lex.token_pos++;
                int64_t align_val = 0;
                if (c->lex.token_pos < c->lex.token_count && is_type_specifier(c, c->lex.tokens[c->lex.token_pos].type)) {
                    ZeroCCType atype = zero_cc_parse_type_name(c);
                    align_val = atype.align > 0 ? (int64_t)atype.align : 1;
                } else {
                    align_val = zero_cc_eval_const_expr(c);
                }
                if (align_val > 0) {
                    decl_align_spec = align_val;
                    if ((size_t)align_val > c11_align_spec) c11_align_spec = (size_t)align_val;
                    /* Alignments above 16 are guaranteed at lowering time by
                     * the runtime SP realign prologue (x86-64) - see the
                     * frame-size note in zero_cc_lower_ast, which also warns
                     * when the function is ineligible (VLA/variadic/other
                     * ISA) and falls back to 16. */
                }
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
                    c->lex.token_pos++;
                }
            }
        } else if (c->lex.tokens[c->lex.token_pos].type == TK_STATIC) {
            is_static_local = true;  /* Sprint 37 */
            c->lex.token_pos++;
        } else if (c->lex.tokens[c->lex.token_pos].type == TK_EXTERN) {
            is_extern = true;
            c->lex.token_pos++;
        } else if (c->lex.tokens[c->lex.token_pos].type == TK_INLINE) {
            /* `inline` on a block-scope function definition (c-torture
             * execute/20010605-1, compile/20010903-2): the nested-function
             * trampoline model has no inline expansion, so the specifier
             * is accepted and otherwise ignored (like C's `auto`). */
            c->lex.token_pos++;
        } else if (c->lex.tokens[c->lex.token_pos].type == TK_AUTO) {
            /* C23 `auto` type deduction: the type is inferred from the
             * initializer expression during semantic analysis. Record it
             * here; the implicit-int path below is skipped when `auto` is
             * present without an explicit type specifier. */
            is_auto = true;
            c->lex.token_pos++;
        } else {
            if (c->lex.tokens[c->lex.token_pos].type == TK_REGISTER) is_register = true;
            if (c->lex.tokens[c->lex.token_pos].type == TK_THREAD_LOCAL) is_thread_local = true;
            c->lex.token_pos++;
        }
        zero_cc_parse_cleanup_attr(c, &cleanup_default);
    }

    if (c->lex.token_pos < c->lex.token_count) {
        t = c->lex.tokens[c->lex.token_pos].type;
    }

    /* GNU vector attribute marker (`__zc_vector_size__(N)`, emitted by the
     * preprocessor from `__attribute__((__vector_size__(N)))`). It may lead
     * the declaration (before the base type specifier) - probe and consume
     * it when the next token is a type specifier so the declaration gate
     * below sees the real base type. It may also trail the base specifier
     * (consumed just before the declarator below). */
    size_t vec_attr_size = 0;
    size_t align_attr_val = 0;
    {
        size_t save = c->lex.token_pos;
        size_t probe = 0;
        if (zero_cc_parse_vector_attr(c, &c->lex.token_pos, &probe)) {
            if (c->lex.token_pos < c->lex.token_count && is_type_specifier(c, c->lex.tokens[c->lex.token_pos].type)) {
                vec_attr_size = probe;
                t = c->lex.tokens[c->lex.token_pos].type;
            } else {
                c->lex.token_pos = save; /* not a declaration; leave tokens alone */
            }
        }
        if (vec_attr_size == 0) {
            size_t save2 = c->lex.token_pos;
            if (zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) {
                if (c->lex.token_pos < c->lex.token_count && is_type_specifier(c, c->lex.tokens[c->lex.token_pos].type)) {
                    align_attr_val = probe;
                    t = c->lex.tokens[c->lex.token_pos].type;
                } else {
                    c->lex.token_pos = save2;
                }
            }
        }
        if (vec_attr_size == 0 && align_attr_val == 0) {
            size_t save3 = c->lex.token_pos;
            size_t probe2 = 0;
            if (zero_cc_parse_mode_attr(c, &c->lex.token_pos, &probe2)) {
                /* Gate-only: consume the marker so the declaration gate
                 * below sees the real base type. The width is not applied
                 * in this path (mode-on-local-decl was unsupported before
                 * marker emission, so ignoring it preserves parity). */
                if (c->lex.token_pos < c->lex.token_count && is_type_specifier(c, c->lex.tokens[c->lex.token_pos].type)) {
                    t = c->lex.tokens[c->lex.token_pos].type;
                } else {
                    c->lex.token_pos = save3;
                }
            }
        }
    }

    zero_cc_parse_cleanup_attr(c, &cleanup_default);
    t = c->lex.tokens[c->lex.token_pos].type;
    /* Block-scoped enum definition / declaration */
    size_t q = c->lex.token_pos + 1; /* past `__attribute__((packed))` */
    zero_cc_consume_packed_attr_at(c, &q);
    if (t == TK_ENUM && q < c->lex.token_count &&
        (c->lex.tokens[q].type == TK_LBRACE ||
         /* C23 anonymous fixed-enum: `enum : int { ... }` */
         c->lex.tokens[q].type == TK_COLON ||
         (c->lex.tokens[q].type == TK_IDENT &&
          q + 1 < c->lex.token_count &&
          (c->lex.tokens[q + 1].type == TK_LBRACE ||
           /* C23 fixed underlying type: `enum e : int { ... }` */
           c->lex.tokens[q + 1].type == TK_COLON ||
           c->lex.tokens[q + 1].type == TK_SEMI)))) {
        /* Sprint 781 (nginx): only a bare enum definition/declaration
         * (no declarator) takes the stmt path, which registers
         * declarators as GLOBALS. With a declarator
         * (`enum { ... } state;`) fall through to the normal local
         * declaration path so the variable is a local; previously it
         * became a global `state` in every TU (link multiple
         * definition). Scan to the end of the enum body: a following
         * ';' means no declarator. */
        size_t scan = c->lex.token_pos + 1;
        int brace_depth = 0;
        bool bare = false;
        while (scan < c->lex.token_count) {
            int tt = c->lex.tokens[scan].type;
            if (tt == TK_LBRACE) brace_depth++;
            else if (tt == TK_RBRACE) {
                brace_depth--;
                if (brace_depth == 0) {
                    bare = scan + 1 < c->lex.token_count &&
                           c->lex.tokens[scan + 1].type == TK_SEMI;
                    break;
                }
            } else if (tt == TK_SEMI && brace_depth == 0) {
                bare = true;
                break;
            }
            scan++;
        }
        if (bare) {
            zero_cc_stmt_enum(c);
            *out_ref = AST_NULL; return true;
        }
    }

    /* C89 implicit int (`register length;` / `x;`): default the base to
     * int and leave the name token for the declarator parser. */
    bool implicit_int_local = false;
    bool auto_deduce = false;         /* C23 `auto` type deduction pending */
    /* A name already declared (global, extern object, or function) makes
     * `name = expr;` an ASSIGNMENT, not an implicit-int declaration -
     * extern variables live in the function table as is_object entries,
     * so probe it too (c-torture driver float2: `ratio = ratio * v;`
     * with `extern double ratio;` mis-parsed as a shadowing declaration). */
    bool name_already_declared = !!(find_global_var(c, c->lex.tokens[c->lex.token_pos].str_val) ||
        zero_cc_find_local(c, c->lex.tokens[c->lex.token_pos].str_val));
    if (!name_already_declared) {
        for (size_t fi = 0; fi < c->syms.function_count; fi++) {
            if (strcmp(c->syms.functions[fi].name, c->lex.tokens[c->lex.token_pos].str_val) == 0) {
                name_already_declared = true;
                break;
            }
        }
    }
    if (t == TK_IDENT &&
        !zero_cc_find_typedef(c, c->lex.tokens[c->lex.token_pos].str_val) &&
        !zero_cc_find_struct(c, c->lex.tokens[c->lex.token_pos].str_val) &&
        !zero_cc_find_enum(c, c->lex.tokens[c->lex.token_pos].str_val) &&
        !name_already_declared &&
        !zero_cc_tok_is_complex_spec(c->lex.tokens[c->lex.token_pos].str_val)) {
        size_t ln = c->lex.token_pos + 1;
        if (ln < c->lex.token_count &&
            (c->lex.tokens[ln].type == TK_SEMI || c->lex.tokens[ln].type == TK_COMMA ||
             c->lex.tokens[ln].type == TK_ASSIGN || c->lex.tokens[ln].type == TK_LBRACKET)) {
            if (!is_auto) {
                /* C89 implicit-int: default to int only when `auto` is NOT
                 * present. With C23 `auto`, the type is deduced from the
                 * initializer during semantic analysis. */
                t = TK_INT;
                implicit_int_local = true;
            } else {
                /* C23 `auto`: use a void placeholder for deduction and
                 * leave the identifier for the declarator parser. */
                t = TK_VOID;
                implicit_int_local = true;
                auto_deduce = true;
            }
        }
    }
    /* Use the existing va_list resolver without changing shared type-name lookahead. */
    bool is_decl_type = is_type_specifier(c, t) || (t == TK_IDENT && c->lex.token_pos < c->lex.token_count &&
        strncmp(c->lex.tokens[c->lex.token_pos].str_val, "__builtin_", 10) == 0 && strstr(c->lex.tokens[c->lex.token_pos].str_val, "va_list"));
    /* C23 `auto` with a non-identifier declarator (`auto *p = &x;`): after
     * consuming `auto`, the next token may be `*` (pointer), `(`
     * (function pointer), etc. Force a type-specifier token so the normal
     * declaration path runs and the declarator parser owns the `*`/etc. */
    if (is_auto && !auto_deduce && !is_decl_type) {
        t = TK_VOID;
        implicit_int_local = true;
        auto_deduce = true;
        is_decl_type = true;
    }
    if (is_decl_type) {
        size_t type_start_pos = c->lex.token_pos;
        ZeroCCTokType type_tok = t;
        bool decl_is_unsigned = false, decl_is_signed = false;
        bool decl_is_long_double = false, decl_is_long_long = false, suffix_complex = false;
        ZeroCCType typeof_base_type_early; memset(&typeof_base_type_early, 0, sizeof(typeof_base_type_early));
        /* Prefix complex, incl. `_Atomic _Complex double x;` (Sprint 522:
         * the _Atomic branch sized it as one part). */
        bool prefix_complex = (t == TK_IDENT && c->lex.token_pos < c->lex.token_count &&
            zero_cc_tok_is_complex_spec(c->lex.tokens[c->lex.token_pos].allocated_str ?
                                        c->lex.tokens[c->lex.token_pos].allocated_str
                                        : c->lex.tokens[c->lex.token_pos].str_val));
        if (!prefix_complex && t == TK_ATOMIC && c->lex.token_pos + 1 < c->lex.token_count &&
            c->lex.tokens[c->lex.token_pos + 1].type == TK_IDENT &&
            zero_cc_tok_is_complex_spec(c->lex.tokens[c->lex.token_pos + 1].allocated_str ?
                c->lex.tokens[c->lex.token_pos + 1].allocated_str : c->lex.tokens[c->lex.token_pos + 1].str_val)) {
            prefix_complex = true; is_atomic = true; c->lex.token_pos++; /* _Complex below */
        }
        if (prefix_complex) {
            c->lex.token_pos++;
            ZeroCCType cx_inner;
            if (zero_cc_token_is_complex_inner_base(c, c->lex.token_pos)) {
                cx_inner = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
                /* The type-name parser also consumes pointer suffixes
                 * (`double *` in `_Complex double *c`), but for a local
                 * declaration the declarator stack below must own those
                 * stars: `_Complex double *c` is a POINTER TO complex, not
                 * a complex of pointers.  Walk the position back over the
                 * consumed [star (qualifiers|attrs)]* suffix - the base
                 * specifier's last token is always a type keyword, so the
                 * walk stops exactly at its end. */
                while (c->lex.token_pos > 0 &&
                       (c->lex.tokens[c->lex.token_pos - 1].type == TK_STAR ||
                        c->lex.tokens[c->lex.token_pos - 1].type == TK_CONST ||
                        c->lex.tokens[c->lex.token_pos - 1].type == TK_VOLATILE ||
                        c->lex.tokens[c->lex.token_pos - 1].type == TK_RESTRICT)) {
                    c->lex.token_pos--;
                }
                /* The parser returned the suffix-included type (e.g. ptr to
                 * double); the complex element is the scalar base only. */
                while (cx_inner.tag == TYPE_PTR && cx_inner.base) {
                    cx_inner = *cx_inner.base;
                }
            } else {
                /* Standalone `_Complex` means `_Complex double` (GNU). */
                cx_inner = zero_cc_type_double();
            }
            if (cx_inner.is_atomic) is_atomic = true; /* `_Complex _Atomic double` */
            zc_reject_complex_decimal(c, &cx_inner);
            typeof_base_type_early = zero_cc_type_complex(&cx_inner);
        } else if (!implicit_int_local) {
            c->lex.token_pos++;
        }
        ZeroCCType typeof_base_type; memset(&typeof_base_type, 0, sizeof(typeof_base_type));
        bool has_typeof_base = prefix_complex;
        if (prefix_complex) typeof_base_type = typeof_base_type_early;
        ZeroCCType anon_struct_type; memset(&anon_struct_type, 0, sizeof(anon_struct_type));
        bool has_anon_struct = false;
        /* The declaration defines a block-scope struct/union with VLA
         * members: the lowering must capture the member dimensions at
         * definition time (NODE_DECL_VLA_STRUCT_DEF). */
        bool defines_vla_struct = false; char defines_vla_struct_tag[128] = {0};
        if (type_tok == TK_TYPEOF || type_tok == TK_TYPEOF_UNQUAL) {
            has_typeof_base = true;
            bool unqual = (type_tok == TK_TYPEOF_UNQUAL);
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                c->lex.token_pos++;
                if (zero_cc_tok_is_type_start(c, c->lex.token_pos)) {
                    typeof_base_type = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
                } else {
                    typeof_base_type = zero_cc_type_of_comma(c, &c->lex.token_pos);
                }
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
                    c->lex.token_pos++;
                }
            } else {
                typeof_base_type = zero_cc_type_int();
            }
            if (unqual) {
                typeof_base_type.is_const = false;
                typeof_base_type.is_volatile = false;
                typeof_base_type.is_restrict = false;
                typeof_base_type.is_atomic = false;
            }
        }
        /* Consume a leading signed/unsigned qualifier: `unsigned char x;`,
         * `signed short y;`, bare `unsigned z;`. Without this the base
         * specifier is misread and narrow-int locals/params get the wrong
         * signedness tag (e.g. `unsigned char` -> TYPE_INT8). */
        if (type_tok == TK_UNSIGNED || type_tok == TK_SIGNED) {
            decl_is_unsigned = (type_tok == TK_UNSIGNED);
            decl_is_signed = (type_tok == TK_SIGNED);
            while (c->lex.token_pos < c->lex.token_count &&
                   (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                    c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
                    c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT)) {
                if (c->lex.tokens[c->lex.token_pos].type == TK_CONST) is_const = true;
                else if (c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) is_volatile = true;
                c->lex.token_pos++;
            }
            if (c->lex.token_pos < c->lex.token_count &&
                (c->lex.tokens[c->lex.token_pos].type == TK_INT ||
                 c->lex.tokens[c->lex.token_pos].type == TK_CHAR ||
                 c->lex.tokens[c->lex.token_pos].type == TK_SHORT ||
                 c->lex.tokens[c->lex.token_pos].type == TK_LONG)) {
                type_tok = c->lex.tokens[c->lex.token_pos].type;
                type_start_pos = c->lex.token_pos;
                c->lex.token_pos++;
                if (type_tok == TK_SHORT && c->lex.token_pos < c->lex.token_count &&
                    c->lex.tokens[c->lex.token_pos].type == TK_INT) c->lex.token_pos++;
                if (type_tok == TK_LONG) {
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LONG) {
                        c->lex.token_pos++; /* long long */
                        decl_is_long_long = true;
                    }
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_INT) c->lex.token_pos++; /* long [long] int */
                }
            } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                       zc_name_int128_kind(c->lex.tokens[c->lex.token_pos].allocated_str ?
                                           c->lex.tokens[c->lex.token_pos].allocated_str
                                           : c->lex.tokens[c->lex.token_pos].str_val) != 0) {
                /* GNU `unsigned __int128` / `signed __int128` / redundant
                 * `unsigned __uint128_t`: the 128-bit base follows the
                 * qualifier (Sprint 113 - c-torture int128 bucket). */
                type_tok = TK_IDENT;
                type_start_pos = c->lex.token_pos;
                c->lex.token_pos++;
            } else {
                type_tok = TK_INT;  /* bare `unsigned` / `signed` */
            }
        } else if (type_tok == TK_LONG) {
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LONG) {
                c->lex.token_pos++;
                decl_is_long_long = true;
            }
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_DOUBLE_KW) {
                /* `long double` (C99 6.2.5): model as the 16-byte
                 * is_long_double type, not a plain double (c-torture
                 * execute/ieee/copysign1/2: sizeof(long double) locals
                 * and full-size memcmps). */
                type_start_pos = c->lex.token_pos;
                type_tok = TK_DOUBLE_KW;
                decl_is_long_double = !zc_long_double_is_double(c);
                c->lex.token_pos++;
            }
            if (c->lex.token_pos < c->lex.token_count && (c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED || c->lex.tokens[c->lex.token_pos].type == TK_SIGNED)) {
                decl_is_unsigned = (c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED);
                c->lex.token_pos++;
            }
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_INT) c->lex.token_pos++;
        } else if (type_tok == TK_SHORT) {
            if (c->lex.token_pos < c->lex.token_count && (c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED || c->lex.tokens[c->lex.token_pos].type == TK_SIGNED)) {
                decl_is_unsigned = (c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED);
                c->lex.token_pos++;
            }
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_INT) c->lex.token_pos++;
        }
        bool packed_attr = false;
        if (type_tok == TK_STRUCT || type_tok == TK_UNION || type_tok == TK_ENUM) {
            /* GNU aligned(N) between the tag keyword and the tag name:
             * `struct __attribute__((aligned(4))) S { ... };` - consume the
             * marker so the real tag name follows. */
            {
                size_t probe = 0;
                while (zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) { /* skip */ }
            }
            /* GNU __attribute__((packed)) in the same positions (marker
             * __zc_packed__): `struct __attribute__((packed)) S`. */
            packed_attr |= zero_cc_consume_packed_attr(c);
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                type_start_pos = c->lex.token_pos;
                c->lex.token_pos++;
            }
            packed_attr |= zero_cc_consume_packed_attr(c);
        }
        /* C99 6.7.2.1: a block-scope declaration may define its aggregate
         * type inline: `struct S { int x; } v;` / `union { int a; } w;`.
         * Parse the body NOW (it precedes the declarator), register it,
         * and use the definition as this declaration's base type.
         * (File-scope definitions go through zero_cc_stmt_typedef_struct.) */
        if ((type_tok == TK_STRUCT || type_tok == TK_UNION) &&
            c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
            if (packed_attr) c->pend.struct_packed = true;
            ZeroCCType st = zero_cc_parse_struct_body(c, type_tok == TK_UNION);
            char tag[128];
            if (c->lex.tokens[type_start_pos].type == TK_IDENT) {
                snprintf(tag, sizeof(tag), "%s", c->lex.tokens[type_start_pos].str_val);
            } else {
                snprintf(tag, sizeof(tag), "__anon_%s_%zu",
                         type_tok == TK_UNION ? "union" : "struct", c->anon_struct_seq++);
            }
            snprintf(st.struct_name, sizeof(st.struct_name), "%s", tag);
            zero_cc_register_struct(c, tag, st);
            has_anon_struct = true;
            anon_struct_type = st;
            if (st.is_vla_struct) {
                defines_vla_struct = true;
                snprintf(defines_vla_struct_tag, sizeof(defines_vla_struct_tag), "%s", tag);
            }
        }
        /* Sprint 781: inline enum body with declarator (decl_enum.h). */
        if (type_tok == TK_ENUM && c->lex.token_pos < c->lex.token_count &&
            (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE ||
             c->lex.tokens[c->lex.token_pos].type == TK_COLON) &&
            zero_cc_parse_inline_enum_body(c, type_start_pos, &anon_struct_type))
            has_anon_struct = true;
        /* Check _Atomic(T) or _Atomic T */
        if (type_tok == TK_ATOMIC) {
            is_atomic = true;
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                c->lex.token_pos++;
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                    zero_cc_tok_is_complex_spec(c->lex.tokens[c->lex.token_pos].allocated_str ?
                        c->lex.tokens[c->lex.token_pos].allocated_str : c->lex.tokens[c->lex.token_pos].str_val)) {
                    /* `_Atomic(_Complex double) x;` (Sprint 522) */
                    typeof_base_type = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
                    has_typeof_base = true; prefix_complex = true;
                } else if (c->lex.token_pos < c->lex.token_count && is_type_specifier(c, c->lex.tokens[c->lex.token_pos].type)) {
                    /* Sprint 1000: `_Atomic(long long)` - parse the
                     * whole type name; consuming one specifier token
                     * left the second `long` to break the declarator. */
                    typeof_base_type = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
                    has_typeof_base = true;
                }
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
                    c->lex.token_pos++;
                }
            } else if (c->lex.token_pos < c->lex.token_count && is_type_specifier(c, c->lex.tokens[c->lex.token_pos].type)) {
                type_tok = c->lex.tokens[c->lex.token_pos].type;
                type_start_pos = c->lex.token_pos;
                c->lex.token_pos++;
                /* Sprint 1000: consume rest of specifier sequence
                 * (see atomic_spec.h). */
                zc_atomic_consume_spec_seq(c, &type_tok, &type_start_pos,
                    &decl_is_unsigned, &decl_is_signed, &decl_is_long_long,
                    &decl_is_long_double);
            }
        }
        /* Also allow type _Atomic, const, volatile x; */
        while (c->lex.token_pos < c->lex.token_count && (c->lex.tokens[c->lex.token_pos].type == TK_ATOMIC ||
                                                 c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                                                 c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
                                                 c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT)) {
            if (c->lex.tokens[c->lex.token_pos].type == TK_ATOMIC) is_atomic = true;
            if (c->lex.tokens[c->lex.token_pos].type == TK_CONST) is_const = true;
            if (c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) is_volatile = true;
            c->lex.token_pos++;
        }
        /* C99 6.7.2.3 suffix complex: `double _Complex x;` */
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
            !prefix_complex) {
            const char *cn = c->lex.tokens[c->lex.token_pos].allocated_str ?
                             c->lex.tokens[c->lex.token_pos].allocated_str : c->lex.tokens[c->lex.token_pos].str_val;
            if (cn && zero_cc_tok_is_complex_spec(cn)) {
                c->lex.token_pos++;
                suffix_complex = true;
            }
        }

        ZeroCCDeclarator decl;
        zero_cc_declarator_init(&decl);
        /* Sprint 98: K&R (old-style) nested function probe.
         * `type name(a, b) type a; type b; { ... }` - the declarator
         * parser treats each bare identifier in the parameter list as an
         * (unnamed) type, so the K&R declaration block after `)` is never
         * consumed and the definition is mis-parsed. Detect the shape
         * BEFORE the declarator runs and stash the bare parameter names;
         * the is_function branch below overwrites the parsed function
         * chunk and consumes the declaration block. */
        bool kr_nested = false;
        int kr_nested_count = 0;
        const char *kr_nested_names[16];
        size_t kr_name_tok = 0;
        {
            size_t kp = c->lex.token_pos;
            if (kp < c->lex.token_count && c->lex.tokens[kp].type == TK_IDENT &&
                kp + 1 < c->lex.token_count && c->lex.tokens[kp + 1].type == TK_LPAREN) {
                size_t q = kp + 2;
                int d = 1;
                int bare = 0;
                bool shape = true;
                while (q < c->lex.token_count && d > 0) {
                    ZeroCCTokType qt = c->lex.tokens[q].type;
                    if (qt == TK_LPAREN) { shape = false; break; }
                    else if (qt == TK_RPAREN) { d--; if (d == 0) break; }
                    else if (qt == TK_COMMA) { }
                    else if (qt == TK_IDENT) {
                        /* Bare = not a typedef/struct/enum type name, so
                         * `type name` prototypes (f(four_quarters j)) are
                         * not misread as K&R parameter lists. */
                        if (zero_cc_find_typedef(c, c->lex.tokens[q].str_val) ||
                            zero_cc_find_struct(c, c->lex.tokens[q].str_val) ||
                            zero_cc_find_enum(c, c->lex.tokens[q].str_val) ||
                            /* Sprint 765: builtin type names (__int128,
                             * _Float16, _Complex, ...) are specifiers,
                             * not bare K&R parameter names. */
                            is_type_specifier_at(c, q, TK_IDENT)) {
                            shape = false;
                            break;
                        }
                        bare++;
                    }
                    else { shape = false; break; }
                    q++;
                }
                if (shape && d == 0 && bare >= 1 && q < c->lex.token_count &&
                    c->lex.tokens[q - 1].type == TK_IDENT) {
                    size_t after = q + 1;
                    while (after < c->lex.token_count &&
                           (c->lex.tokens[after].type == TK_REGISTER ||
                            c->lex.tokens[after].type == TK_STATIC ||
                            c->lex.tokens[after].type == TK_AUTO ||
                            c->lex.tokens[after].type == TK_EXTERN ||
                            c->lex.tokens[after].type == TK_CONST ||
                            c->lex.tokens[after].type == TK_VOLATILE ||
                            c->lex.tokens[after].type == TK_RESTRICT)) after++;
                    ZeroCCTokType at = (after < c->lex.token_count) ? c->lex.tokens[after].type : TK_EOF;
                    bool decl_or_body = (at == TK_INT || at == TK_CHAR || at == TK_SHORT || at == TK_LONG ||
                                          at == TK_SIGNED || at == TK_UNSIGNED || at == TK_FLOAT_KW ||
                                          at == TK_DOUBLE_KW || at == TK_VOID ||
                                          at == TK_STRUCT || at == TK_UNION || at == TK_ENUM ||
                                          at == TK_TYPEOF || at == TK_TYPEOF_UNQUAL ||
                                          at == TK_CONST || at == TK_VOLATILE || at == TK_RESTRICT ||
                                          at == TK_LBRACE ||
                                          (at == TK_IDENT && (zero_cc_find_typedef(c, c->lex.tokens[after].str_val) ||
                                           zero_cc_find_struct(c, c->lex.tokens[after].str_val) ||
                                           zero_cc_find_enum(c, c->lex.tokens[after].str_val))));
                    if (decl_or_body) {
                        kr_nested = true;
                        kr_name_tok = kp;
                        size_t r = kp + 2;
                        while (r < q) {
                            if (c->lex.tokens[r].type == TK_IDENT && kr_nested_count < 16) {
                                kr_nested_names[kr_nested_count++] = zero_cc_intern_string(c, c->lex.tokens[r].str_val);
                            }
                            r++;
                        }
                    }
                }
            }
        }
        /* Vector attribute trailing the base specifier: `signed char
         * __attribute__((__vector_size__(16))) V;` - and aligned(N):
         * `struct x { ... } __attribute__((aligned(32))) X;` */
        zero_cc_parse_cleanup_attr(c, &cleanup_default);
        if (vec_attr_size == 0) {
            size_t probe = 0;
            if (zero_cc_parse_vector_attr(c, &c->lex.token_pos, &probe)) vec_attr_size = probe;
        }
        if (align_attr_val == 0) {
            size_t probe = 0;
            if (zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) align_attr_val = probe;
        }
        zero_cc_parse_cleanup_attr(c, &cleanup_default);
        skip_c23_attributes(c);
        if (!zero_cc_parse_declarator(c, arena, ctx, &decl, false)) {
            *out_ref = AST_NULL; return true;
        }
        skip_c23_attributes(c);
        /* GNU aligned(N) trailing the declarator:
         * `short a[4] __attribute__((aligned(16)));` - the marker follows
         * the full declarator; pick it up here so the application below
         * (and the ';' / initializer that follows) parses cleanly. */
        const char *cleanup = cleanup_default;
        for (;;) {
            size_t probe = 0;
            zero_cc_parse_cleanup_attr(c, &cleanup);
            if (!zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) break;
            if (probe > align_attr_val) align_attr_val = probe;
        }
        if (decl.name) {
            const char *vname = decl.name;
            bool is_function = zero_cc_declarator_is_function(&decl);

            if (is_function) {
                if (cleanup) diag_report_error_at_token(c, "cleanup requires an automatic object");
                /* Build canonical return type and function TypeInfo */
                ZeroCCType base_ret = has_typeof_base ? typeof_base_type : zero_cc_resolve_base_type(c, type_tok, c->lex.tokens[type_start_pos].str_val);
                if (decl_is_long_long) {
                    base_ret = zero_cc_type_int64(), base_ret.long_rank = !zc_long_is_32(c);
                }
                if (decl_is_long_double && base_ret.tag == TYPE_DOUBLE && !zc_long_double_is_double(c)) {
                    base_ret = zero_cc_type_long_double();
                }
                if (suffix_complex && !zero_cc_type_is_complex(&base_ret)) {
                    zc_reject_complex_decimal(c, &base_ret);
                    base_ret = zero_cc_type_complex(&base_ret);
                }
                if (decl_is_signed && base_ret.is_plain_char) {
                    base_ret.tag = TYPE_INT8;
                    base_ret.is_plain_char = false;
                }
                if (decl_is_unsigned) {
                    base_ret.is_plain_char = false;
                    if (base_ret.tag == TYPE_INT8) base_ret.tag = TYPE_UINT8;
                    else if (base_ret.tag == TYPE_INT16) base_ret.tag = TYPE_UINT16;
                    else if (base_ret.tag == TYPE_INT32) base_ret.tag = TYPE_UINT32;
                    else if (base_ret.tag == TYPE_INT64) base_ret.tag = TYPE_UINT64;
                    else if (base_ret.tag == TYPE_INT128) base_ret.tag = TYPE_UINT128;
                }
                base_ret.is_const |= is_const;
                base_ret.is_volatile |= is_volatile;
                base_ret.is_atomic = is_atomic;
                if (vec_attr_size > 0) {
                    base_ret = zero_cc_type_vector(&base_ret, vec_attr_size);
                }

                ZeroCCType ret_type = zero_cc_declarator_apply_return(&decl, base_ret);
                zc_reject_complex_ll32(c, &ret_type);
                /* C99 6.7.5.3: a function cannot return a function type
                 * (e.g. `func f(void);` with `typedef int func(void);`). */
                if (ret_type.is_func) {
                    diag_report_error_at_token(c, "function '%s' cannot return a function", vname);
                    *out_ref = AST_NULL; return true;
                }
                TypeInfo *ret_ti = zero_cc_type_to_typeinfo(ctx->perm_arena, ret_type);

                const ZeroCCDeclaratorChunk *fc = zero_cc_declarator_get_function_chunk(&decl);
                if (!fc) fc = &decl.stack[0];
                /* Sprint 98: K&R nested function - the declarator parsed the
                 * bare-identifier list as unnamed (int) parameters. Rebuild
                 * the function chunk from the probed names and consume the
                 * K&R declaration block (which the declarator left in the
                 * stream) so the body `{` follows. */
                if (kr_nested) {
                    ZeroCCDeclaratorChunk kr_fc;
                    memset(&kr_fc, 0, sizeof(kr_fc));
                    kr_fc.kind = ZERO_CC_DECL_CHUNK_FUNCTION;
                    kr_fc.param_count = (size_t)kr_nested_count;
                    kr_fc.has_prototype = false;
                    kr_fc.is_variadic = false;
                    bool kr_matched[64];
                    for (int mi = 0; mi < 64; mi++) kr_matched[mi] = false;
                    for (int pi = 0; pi < kr_nested_count && pi < 64; pi++) {
                        ZeroCCType kt = zero_cc_type_int(); /* int default (C89) */
                        kr_fc.param_tis[pi] = zero_cc_type_to_typeinfo(ctx->perm_arena, kt);
                    }
                    /* The declarator parsed each bare identifier as an
                     * (unnamed) type and consumed the FIRST keyword of the
                     * K&R declaration block as a bogus parameter name.  The
                     * tokens are the whole file: re-locate the matching `)`
                     * of the parameter list and rewind the stream to just
                     * past it, so the declaration block parses intact. */
                    {
                        size_t rr = kr_name_tok + 2;
                        int dd = 1;
                        while (rr < c->lex.token_count && dd > 0) {
                            if (c->lex.tokens[rr].type == TK_LPAREN) dd++;
                            else if (c->lex.tokens[rr].type == TK_RPAREN) dd--;
                            rr++;
                        }
                        c->lex.token_pos = rr;
                    }
                    while (c->lex.token_pos < c->lex.token_count &&
                           c->lex.tokens[c->lex.token_pos].type != TK_LBRACE &&
                           c->lex.tokens[c->lex.token_pos].type != TK_SEMI &&
                           c->lex.tokens[c->lex.token_pos].type != TK_EOF) {
                        const char *dn[16];
                        ZeroCCType dt[16];
                        int n = zero_cc_parse_kr_decl(c, dn, dt, 16);
                        if (n < 0) {
                            diag_report_error_at_token(c, "invalid K&R parameter declaration in function '%s'", vname);
                            while (c->lex.token_pos < c->lex.token_count &&
                                   c->lex.tokens[c->lex.token_pos].type != TK_LBRACE &&
                                   c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                            break;
                        }
                        for (int k = 0; k < n; k++) {
                            bool matched = false;
                            for (int pi = 0; pi < kr_nested_count; pi++) {
                                if (strcmp(kr_nested_names[pi], dn[k]) == 0) {
                                    if (kr_matched[pi]) {
                                        diag_report_error_at_token(c, "redefinition of parameter '%s'", dn[k]);
                                    } else {
                                        kr_matched[pi] = true;
                                        ZeroCCType kt = dt[k];
                                        kr_fc.param_tis[pi] = zero_cc_type_to_typeinfo(ctx->perm_arena, kt);
                                    }
                                    matched = true;
                                    break;
                                }
                            }
                            if (!matched) {
                                diag_report_error_at_token(c, "declaration for parameter '%s' but no such parameter", dn[k]);
                            }
                        }
                    }
                    fc = &kr_fc;
                }
                ASTRef param_list = fc->param_list;
                TypeInfo *fn_ti = type_function(ctx->perm_arena, ret_ti, fc->param_count > 0 ? (TypeInfo **)fc->param_tis : NULL, fc->param_count, fc->is_variadic);
                fn_ti->details.function.is_prototype = fc->has_prototype; fn_ti->details.function.is_ms_abi = fc->is_ms_abi; fn_ti->details.function.a32_pcs = fc->a32_pcs;

                /* Function definition or prototype */
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
                    if (zero_cc_declarator_is_function(&decl) && c->lex.token_pos > 0 &&
                        /* Inside a block = GNU nested function (trampoline).
                         * Phase 1: JIT-only, x86-64, no closure capture.
                         * Register the signature, save the body token range,
                         * skip past the body, and return a decl node so the
                         * name is visible in scope.  The body is compiled
                         * after the enclosing function is lowered (see
                         * zero_cc_compile_function in compile.h). */
                        true) {
                        /* Save body start (points at '{') */
                        size_t body_start = c->lex.token_pos;

                        /* Register the nested function in c->syms.functions */
                        if (c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
                            ZeroCCFunction *nf = &c->syms.functions[c->syms.function_count++];
                            memset(nf, 0, sizeof(*nf));
                            snprintf(nf->name, sizeof(nf->name), "%s", vname);
                            zero_cc_fn_set_asm_name(c, vname, decl.asm_name);
                            nf->text_offset = 0;       /* set when compiled */
                            nf->return_type = ret_type;
                            nf->returns_struct = (ret_type.tag == TYPE_STRUCT || ret_type.tag == TYPE_UNION ||
                                                  (ret_type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&ret_type)));
                            nf->ret_struct_sz = ret_type.size;
                            nf->is_prototype = false;
                            nf->has_prototype = fc->has_prototype;
                            nf->is_variadic = fc->is_variadic; nf->is_ms_abi = fc->is_ms_abi && !c->is_win64_abi && !c->loc.count; nf->ms_abi_captures = fc->is_ms_abi && !c->is_win64_abi && c->loc.count;
                            nf->a32_pcs = fc->a32_pcs; if (fc->is_variadic && fc->a32_pcs == 2) { diag_report_error_at_token(c, "variadic functions must use the base AAPCS variant"); c->diag.had_error = 1; }
                            nf->is_nested = true;
                            /* Nested functions are block-scoped and may share
                             * source names in different enclosing functions
                             * (e.g. three `nested` fns in c-torture
                             * execute/20061220-1.c). Emit each under a unique
                             * symbol name; call sites resolve the right one
                             * via the enclosing chain (see
                             * zero_cc_resolve_callee in lowering/call.c). */
                            char nf_nm_tmp[128];
                            snprintf(nf_nm_tmp, sizeof(nf_nm_tmp), "%s", nf->name);
                            snprintf(nf->nested_sym_name, sizeof(nf->nested_sym_name),
                                     "__zf%u_%.112s", (unsigned)(c->syms.function_count - 1), nf_nm_tmp);
                            nf->is_static = true; /* TU-internal linkage (STB_LOCAL) */
                            nf->nested_body_start = body_start; zc_save_local_labels(c, nf);
                            /* Phase 2: capture all enclosing locals as hidden
                             * leading parameters. The nested function's
                             * signature becomes:
                             *   ret_type nested_fn(captured_0, captured_1, ...,
                             *                      user_param_0, user_param_1, ...)
                             * Callers pass the current values of captured
                             * variables when invoking the nested function. */
                            nf->nested_enclosing_fn_idx = c->syms.tramp_pool_parse_owner - 1; /* the body being parsed */
                            /* Capture only the locals still in scope here. */
                            size_t live = 0;
                            for (size_t ci = 0; ci < c->loc.count; ci++)
                                if (!c->loc.syms[ci].scope_ended) live++;
                            nf->enclosing_local_count = live;
                            if (live > 0) {
                                Arena *farena = zero_cc_get_fn_arena(c);
                                nf->enclosing_local_snapshot = (ZeroCCSym *)arena_alloc(farena, live * sizeof(ZeroCCSym));
                                for (size_t ci = 0, k = 0; ci < c->loc.count; ci++)
                                    if (!c->loc.syms[ci].scope_ended) nf->enclosing_local_snapshot[k++] = c->loc.syms[ci];
                                nf->nested_captured_count = live;
                                /* Total parameters = captured + user params */
                                size_t total_param_count = live + fc->param_count;
                                nf->param_count = total_param_count;
                                if (total_param_count > 0) {
                                    nf->param_names = (const char **)arena_alloc(farena, total_param_count * sizeof(const char *));
                                    nf->param_types = (ZeroCCType *)arena_alloc(farena, total_param_count * sizeof(ZeroCCType));
                                    /* Phase 3a: per-capture by-ref flags +
                                     * original (pointee) types for the mirror
                                     * locals added in the nested setup. */
                                    nf->nested_capture_byref = (bool *)arena_alloc(farena, live * sizeof(bool));
                                    nf->nested_capture_types = (ZeroCCType *)arena_alloc(farena, live * sizeof(ZeroCCType));
                                    /* Captured variables come first */
                                    size_t pi = 0;
                                    for (size_t ci = 0; ci < live; ci++, pi++) {
                                        ZeroCCType lt = nf->enclosing_local_snapshot[ci].type;
                                        /* Sprint 527: long double (16B slot,
                                         * double-width value) captures by
                                         * reference too - by-value FP capture
                                         * placement desynced from the MC
                                         * emitter's fpslot table and shifted
                                         * user FP args. */
                                        /* Sprint 579: aggregate/_Complex/
                                         * vector/__int128 captures are
                                         * by-reference too. By-value
                                         * marshalling disagreed three ways
                                         * (caller one GP unit, callee chunk/
                                         * MEMORY layout, trampoline hidden
                                         * pointer) and segfaulted; GNU
                                         * nested functions alias the
                                         * enclosing object anyway. VLA and
                                         * function captures stay excluded. */
                                        bool scalar_small = (!lt.is_vla && !lt.is_func && lt.size > 0);
                                        /* Phase 3a: scalar captures (int,
                                         * pointer, float, double, ...) of
                                         * size <= 8 are passed BY REFERENCE:
                                         * the hidden param is a pointer to
                                         * the enclosing slot; the nested
                                         * function mirrors the pointee into
                                         * a same-named local so writes are
                                         * visible to the enclosing function.
                                         * Aggregate captures stay by-value. */
                                        nf->nested_capture_types[ci] = lt;
                                        nf->nested_capture_byref[ci] = scalar_small;
                                        if (scalar_small) {
                                            ZeroCCType *base_copy = (ZeroCCType *)arena_alloc(farena, sizeof(ZeroCCType));
                                            *base_copy = lt;
                                            ZeroCCType pt;
                                            memset(&pt, 0, sizeof(pt));
                                            pt.tag = TYPE_PTR;
                                            pt.size = 8;
                                            pt.align = 8;
                                            pt.base = base_copy;
                                            nf->param_types[pi] = pt;
                                        } else {
                                            nf->param_types[pi] = lt;
                                        }
                                        /* Keep the capture name on the hidden param:
                                         * there is no mirror local to shadow it, and
                                         * the body's semantic scope registers the
                                         * capture name with the pointee type while
                                         * lowering routes accesses through the param
                                         * (is_capture_mirror). */
                                        nf->param_names[pi] = zero_cc_intern_string(c, nf->enclosing_local_snapshot[ci].name);
                                    }
                                    /* Then user parameters */
                                    if (kr_nested) {
                                        for (size_t ui = 0; ui < fc->param_count && ui < (size_t)kr_nested_count; ui++, pi++) {
                                            nf->param_names[pi] = zero_cc_intern_string(c, kr_nested_names[ui]);
                                            TypeInfo *ti = (ui < sizeof(fc->param_tis) / sizeof(fc->param_tis[0])) ? fc->param_tis[ui] : NULL;
                                            nf->param_types[pi] = zc_nested_param_type(c, ti);
                                        }
                                    } else {
                                    ASTRef pl = param_list;
                                    for (size_t ui = 0; ui < fc->param_count && pl != AST_NULL; ui++, pi++, pl = zero_cc_ast_get(arena, pl) ? zero_cc_ast_get(arena, pl)->next : AST_NULL) {
                                        ZeroCCASTNode *pn = zero_cc_ast_get(arena, pl);
                                        nf->param_names[pi] = (pn && pn->s.str && pn->s.str[0])
                                            ? zero_cc_intern_string(c, pn->s.str) : "";
                                        TypeInfo *ti = (ui < sizeof(fc->param_tis) / sizeof(fc->param_tis[0])) ? fc->param_tis[ui] : NULL;
                                        nf->param_types[pi] = zc_nested_param_type(c, ti);
                                    }
                                    }
                                }
                            } else {
                                nf->param_count = fc->param_count;
                                if (fc->param_count > 0) {
                                    Arena *farena = zero_cc_get_fn_arena(c);
                                    nf->param_names = (const char **)arena_alloc(farena, fc->param_count * sizeof(const char *));
                                    nf->param_types = (ZeroCCType *)arena_alloc(farena, fc->param_count * sizeof(ZeroCCType));
                                    /* Walk the param list AST to extract names;
                                     * param types come from fc->param_tis (TypeInfo). */
                                    if (kr_nested) {
                                        for (size_t pi2 = 0; pi2 < fc->param_count && pi2 < (size_t)kr_nested_count; pi2++) {
                                            nf->param_names[pi2] = zero_cc_intern_string(c, kr_nested_names[pi2]);
                                            TypeInfo *ti = (pi2 < sizeof(fc->param_tis) / sizeof(fc->param_tis[0])) ? fc->param_tis[pi2] : NULL;
                                            nf->param_types[pi2] = zc_nested_param_type(c, ti);
                                        }
                                    } else {
                                    ASTRef pl = param_list;
                                    for (size_t pi = 0; pi < fc->param_count && pl != AST_NULL; pi++) {
                                        ZeroCCASTNode *pn = zero_cc_ast_get(arena, pl);
                                        nf->param_names[pi] = (pn && pn->s.str && pn->s.str[0])
                                            ? zero_cc_intern_string(c, pn->s.str) : "";
                                        TypeInfo *ti = (pi < sizeof(fc->param_tis) / sizeof(fc->param_tis[0])) ? fc->param_tis[pi] : NULL;
                                        nf->param_types[pi] = zc_nested_param_type(c, ti);
                                        pl = pn ? pn->next : AST_NULL;
                                    }
                                    }
                                }
                            }

                            /* C99 6.7.6.2: save VLA parameter dimension
                             * expressions (the declarator stack keeps each
                             * in p_node->right). The nested function
                             * evaluates them at entry, after the capture
                             * mirror-in, so `char a[2][++N]` sees the
                             * current captured value. The AST nodes live in
                             * this function's body arena (freed at
                             * lowering), so clone them into a dedicated
                             * dim arena - same pattern as
                             * zero_cc_parse_fn_declarator. */
                            {
                                ASTRef pl2 = param_list;
                                for (size_t ui = 0; ui < fc->param_count && pl2 != AST_NULL; ui++) {
                                    ZeroCCASTNode *pn = zero_cc_ast_get(arena, pl2);
                                    pl2 = pn ? pn->next : AST_NULL;
                                    if (!pn || pn->right == AST_NULL) continue;
                                    if (!nf->param_dim_arena) {
                                        ZeroCCASTArena *da = (ZeroCCASTArena *)calloc(1, sizeof(ZeroCCASTArena));
                                        if (!da) break;
                                        zero_cc_ast_arena_init(da, 64);
                                        nf->param_dim_arena = da;
                                        Arena *fa = zero_cc_get_fn_arena(c);
                                        nf->param_dim_exprs = (ASTRef *)arena_alloc(fa, nf->param_count * sizeof(ASTRef));
                                        /* Capture-param slots are never
                                         * written; zero the whole array or
                                         * the entry-eval loop reads garbage. */
                                        memset(nf->param_dim_exprs, 0, nf->param_count * sizeof(ASTRef));
                                    }
                                    /* Clone the whole dim list (a param can
                                     * have several VLA dims, chained via
                                     * next, outermost-to-innermost). */
                                    ZeroCCASTArena *da = (ZeroCCASTArena *)nf->param_dim_arena;
                                    ASTRef head = AST_NULL;
                                    ZeroCCASTNode *prev_node = NULL;
                                    for (ASTRef orig = pn->right; orig != AST_NULL; ) {
                                        ZeroCCASTNode *on = zero_cc_ast_get(arena, orig);
                                        if (!on) break;
                                        ASTRef cl = zero_cc_ast_clone(arena, orig, da);
                                        if (cl == AST_NULL) break;
                                        if (head == AST_NULL) head = cl;
                                        else if (prev_node) prev_node->next = cl;
                                        prev_node = zero_cc_ast_get(da, cl);
                                        orig = on->next;
                                    }
                                    if (head != AST_NULL) {
                                        nf->param_dim_exprs[nf->param_count - fc->param_count + ui] = head;
                                    }
                                }
                            }

                            /* Sprint 99: nonlocal goto - the body may
                             * `goto X;` where X labels an ANCESTOR
                             * function, or `goto *expr;` where the label
                             * value points into an ancestor frame. Such a
                             * jump restores the target scope's (rbp, rsp),
                             * so the nested fn needs one hidden (rbp, rsp)
                             * PAIR param per ancestor scope (outermost
                             * first, after the captures, before the user
                             * params). A conservative token scan decides
                             * the need: any `goto IDENT` whose name is not
                             * a label defined in this body (IDENT ':'
                             * pair), or any computed `goto *` (the target
                             * is only known at runtime and may be in an
                             * ancestor). The scan can only add pairs, never
                             * miss them - a real local label is always an
                             * IDENT ':' pair, so a false positive (extra
                             * pair) is harmless while a false negative
                             * would jump with the wrong frame. */
                            {
                                size_t be = body_start + 1;
                                int bd = 1;
                                while (be < c->lex.token_count && bd > 0) {
                                    if (c->lex.tokens[be].type == TK_LBRACE) bd++;
                                    else if (c->lex.tokens[be].type == TK_RBRACE) bd--;
                                    be++;
                                }
                                char gl[32][64]; int gl_n = 0;
                                char ll[32][64]; int ll_n = 0;
                                for (size_t qi = body_start; qi + 1 < be && qi < c->lex.token_count; qi++) {
                                    if (c->lex.tokens[qi].type == TK_GOTO) {
                                        if (c->lex.tokens[qi + 1].type == TK_IDENT &&
                                                   gl_n < 32) {
                                            snprintf(gl[gl_n], 64, "%.63s", c->lex.tokens[qi + 1].str_val);
                                            gl_n++;
                                        }
                                    }
                                    if (c->lex.tokens[qi].type == TK_IDENT &&
                                        c->lex.tokens[qi + 1].type == TK_COLON &&
                                        ll_n < 32) {
                                        snprintf(ll[ll_n], 64, "%.63s", c->lex.tokens[qi].str_val);
                                        ll_n++;
                                    }
                                }
                                int depth = 0;
                                for (size_t ai = nf->nested_enclosing_fn_idx;
                                     ai != (size_t)-1; ) {
                                    depth++;
                                    if (!c->syms.functions[ai].is_nested) break;
                                    ai = c->syms.functions[ai].nested_enclosing_fn_idx;
                                }
                                bool needs = false;
                                for (int gi = 0; gi < gl_n && !needs; gi++) {
                                    bool local = false;
                                    for (int li2 = 0; li2 < ll_n; li2++) {
                                        if (strcmp(ll[li2], gl[gi]) == 0) local = true;
                                    }
                                    if (!local) needs = true;
                                }
                                if (needs && depth > 0 &&
                                    nf->param_count + 2 * (size_t)depth <= ZERO_CC_MAX_PARAMS) {
                                    Arena *farena = zero_cc_get_fn_arena(c);
                                    size_t new_total = nf->param_count + 2 * (size_t)depth;
                                    const char **nn = (const char **)arena_alloc(farena,
                                        new_total * sizeof(const char *));
                                    ZeroCCType *nt = (ZeroCCType *)arena_alloc(farena,
                                        new_total * sizeof(ZeroCCType));
                                    if (nf->param_names)
                                        memcpy(nn, nf->param_names, nf->param_count * sizeof(const char *));
                                    if (nf->param_types)
                                        memcpy(nt, nf->param_types, nf->param_count * sizeof(ZeroCCType));
                                    /* The ABI order is [captures, pairs,
                                     * user params]: splice the pair params
                                     * right after the captures (the leading
                                     * nested_captured_count entries) so the
                                     * user params keep their trailing slots. */
                                    size_t cap = nf->nested_captured_count;
                                    if (cap > nf->param_count) cap = nf->param_count;
                                    size_t user_n = nf->param_count - cap;
                                    if (user_n > 0) {
                                        memmove(nn + cap + 2 * (size_t)depth, nn + cap,
                                                user_n * sizeof(const char *));
                                        memmove(nt + cap + 2 * (size_t)depth, nt + cap,
                                                user_n * sizeof(ZeroCCType));
                                    }
                                    char pname[48];
                                    for (int pi = 0; pi < depth; pi++) {
                                        ZeroCCType it = zero_cc_type_int64();
                                        snprintf(pname, sizeof(pname), "__nlgbp_%d", pi);
                                        nn[cap + 2 * pi] = zero_cc_intern_string(c, pname);
                                        nt[cap + 2 * pi] = it;
                                        snprintf(pname, sizeof(pname), "__nlbsp_%d", pi);
                                        nn[cap + 2 * pi + 1] = zero_cc_intern_string(c, pname);
                                        nt[cap + 2 * pi + 1] = it;
                                    }
                                    if (nf->param_dim_exprs) {
                                        ASTRef *nd = (ASTRef *)arena_alloc(farena,
                                            new_total * sizeof(ASTRef));
                                        memcpy(nd, nf->param_dim_exprs, cap * sizeof(ASTRef));
                                        if (user_n > 0)
                                            memcpy(nd + cap + 2 * (size_t)depth,
                                                   nf->param_dim_exprs + cap,
                                                   user_n * sizeof(ASTRef));
                                        memset(nd + cap, 0, 2 * (size_t)depth * sizeof(ASTRef));
                                        nf->param_dim_exprs = nd;
                                    }
                                    nf->param_names = nn;
                                    nf->param_types = nt;
                                    nf->param_count = new_total;
                                    nf->goto_pair_count = depth;
                                }
                            }

                            /* Register the callback stub and its data storage. */
                            nf->tramp_stub_fn_idx = -1;
                            bool variadic_chain = c->tgt.hosted_linux && nf->is_variadic && !nf->goto_pair_count &&
                                nf->nested_captured_count && !c->tgt.is_thumb &&
                                (c->tgt.isa == ISA_AARCH32 || c->tgt.isa == ISA_RISCV32);
                            for (size_t ci = 0; variadic_chain && ci < nf->nested_captured_count; ci++)
                                variadic_chain = nf->nested_capture_byref[ci];
                            if ((nf->nested_captured_count > 0 || nf->goto_pair_count > 0) &&
                                (!nf->is_variadic || variadic_chain) &&
                                c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
                                bool stub_ok = true;
                                for (size_t ci = 0; ci < nf->nested_captured_count; ci++) {
                                    if (!nf->nested_capture_byref[ci]) {
                                        size_t csz = nf->nested_capture_types[ci].size;
                                        if (csz == 0 || csz > 32) { stub_ok = false; break; }
                                    }
                                }
                                if (stub_ok && !variadic_chain) {
                                    int units = c->tgt.isa == ISA_X86_64 ? zc_x86_tramp_total_units(c, nf)
                                                                        : zero_cc_tramp_total_units_isa(c, nf);
                                    if (units > ZERO_CC_TRAMP_MAX_UNITS) stub_ok = false;
                                }
                                if (stub_ok) {
                                    nf->has_variadic_chain = variadic_chain;
                                    size_t nf_idx = c->syms.function_count - 1;
                                    char nf_name_tmp[128];
                                    snprintf(nf_name_tmp, sizeof(nf_name_tmp), "%s", nf->name);
                                    snprintf(nf->tramp_stub_name, sizeof(nf->tramp_stub_name),
                                             "__zf%u_%.106s_tramp", (unsigned)nf_idx, nf_name_tmp);
                                    snprintf(nf->tramp_ctx_name, sizeof(nf->tramp_ctx_name),
                                             "__zf%u_%.108s_ctx", (unsigned)nf_idx, nf_name_tmp);
                                    /* Nonlocal goto frame pairs follow captures (16 bytes each). */
                                    nf->tramp_ctx_size = 32 * nf->nested_captured_count +
                                                          16 * (size_t)nf->goto_pair_count;
                                    if (c->x86_tramp_pool_aot && !nf->is_ms_abi &&
                                        !nf->goto_pair_count && c->syms.tramp_pool_parse_owner) {
                                        nf->tramp_pool_owner = c->syms.tramp_pool_parse_owner;
                                        c->syms.functions[nf->tramp_pool_owner - 1].has_tramp_pool_children = true;
                                    }
                                    size_t ctx_storage = nf->tramp_pool_owner ?
                                        ZC_X86_TRAMP_CAPACITY * ZC_X86_TRAMP_SLOT_BYTES : nf->tramp_ctx_size;
                                    /* Pool cells hold frame pointers, not executable bytes. */
                                    ZeroCCType ctx_t;
                                    memset(&ctx_t, 0, sizeof(ctx_t));
                                    ctx_t.tag = TYPE_ARRAY;
                                    ctx_t.size = ctx_storage;
                                    ctx_t.align = 16;
                                    (void)zero_cc_add_global_var(c, nf->tramp_ctx_name, ctx_t,
                                                                  0, ctx_storage, true, false);
                                    /* Reserve the context in .data or .bss for AOT relocation. */
                                    {
                                        size_t coff;
                                        if (ctx_storage >= 256) {
                                            coff = c->out.bss_size;
                                            c->out.bss_size += ctx_storage;
                                        } else {
                                            if (nf->tramp_pool_owner)
                                                while (c->out.data_section.length % 16)
                                                    zero_cc_emit_u8(&c->out.data_section, 0);
                                            coff = c->out.data_section.length;
                                            for (size_t i = 0; i < ctx_storage; i++)
                                                zero_cc_emit_u8(&c->out.data_section, 0);
                                        }
                                        ZeroCCGlobalVar *ctx_gv = find_global_var(c, nf->tramp_ctx_name);
                                        if (ctx_gv) {
                                            ctx_gv->data_offset = coff;
                                            ctx_gv->is_bss = (ctx_storage >= 256);
                                        }
                                    }
                                    ZeroCCFunction *sf = &c->syms.functions[c->syms.function_count++];
                                    memset(sf, 0, sizeof(*sf));
                                    char tramp_tmp[128];
                                    snprintf(tramp_tmp, sizeof(tramp_tmp), "%s", nf->tramp_stub_name);
                                    snprintf(sf->name, sizeof(sf->name), "%s", tramp_tmp);
                                    snprintf(sf->nested_sym_name, sizeof(sf->nested_sym_name),
                                             "%s", tramp_tmp);
                                    sf->is_nested = true;
                                    sf->is_tramp_stub = true; sf->is_static = true;
                                    sf->is_variadic = variadic_chain;
                                    sf->return_type = nf->return_type;
                                    sf->returns_struct = nf->returns_struct;
                                    sf->ret_struct_sz = nf->ret_struct_sz;
                                    size_t uc = nf->param_count - nf->nested_captured_count -
                                                 2 * (size_t)nf->goto_pair_count;
                                    sf->param_count = uc;
                                    if (uc > 0 && nf->param_names && nf->param_types) {
                                        Arena *farena = zero_cc_get_fn_arena(c);
                                        sf->param_names = (const char **)arena_alloc(farena, uc * sizeof(const char *));
                                        sf->param_types = (ZeroCCType *)arena_alloc(farena, uc * sizeof(ZeroCCType));
                                        const char **up = nf->param_names + nf->nested_captured_count +
                                                          2 * nf->goto_pair_count;
                                        const ZeroCCType *ut = nf->param_types + nf->nested_captured_count +
                                                               2 * nf->goto_pair_count;
                                        memcpy(sf->param_names, up, uc * sizeof(const char *));
                                        memcpy(sf->param_types, ut, uc * sizeof(ZeroCCType));
                                    }
                                    nf->tramp_stub_fn_idx = (int)(c->syms.function_count - 1);
                                }
                            }
                        }

                        c->lex.token_pos++; /* '{'; skip its brace-balanced body */
                        int bdepth = 1;
                        while (c->lex.token_pos < c->lex.token_count && bdepth > 0) {
                            if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) bdepth++;
                            else if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) bdepth--;
                            c->lex.token_pos++;
                        }
                        if (c->syms.function_count > 0) {
                            c->syms.functions[c->syms.function_count - 1].nested_body_end = c->lex.token_pos;
                        }

                        ASTRef func_ref = zero_cc_ast_alloc_node(arena, NODE_DECL);
                        ZeroCCASTNode *func_node = zero_cc_ast_get(arena, func_ref);
                        func_node->line = line;
                        func_node->col = col;
                        func_node->s.str = zero_cc_intern_string(c, vname);
                        func_node->s_len = strlen(func_node->s.str);
                        func_node->flags |= NODE_FLAG_FUNC_PROTO;
                        func_node->left = param_list;
                        func_node->right = AST_NULL;
                        decl_node_set_type(ctx, func_node, fn_ti);
                        *out_ref = func_ref; return true;
                    }
                } else {
                    /* Function prototype */
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
                        c->lex.token_pos++;
                    }
                    ASTRef func_ref = zero_cc_ast_alloc_node(arena, NODE_DECL);
                    ZeroCCASTNode *func_node = zero_cc_ast_get(arena, func_ref);
                    func_node->line = line;
                    func_node->col = col;
                    func_node->s.str = zero_cc_intern_string(c, vname);
                    func_node->s_len = strlen(func_node->s.str);
                    func_node->flags |= NODE_FLAG_FUNC_PROTO;
                    func_node->left = param_list;
                    func_node->right = AST_NULL;
                    decl_node_set_type(ctx, func_node, fn_ti);

                    /* Register in c->syms.functions if not already registered */
                    if (!zero_cc_find_function(c, vname) && c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
                        ZeroCCFunction *fn = &c->syms.functions[c->syms.function_count++];
                        snprintf(fn->name, sizeof(fn->name), "%s", vname);
                        fn->text_offset = 0;
                        fn->return_type = ret_type;
                        fn->returns_struct = (ret_type.tag == TYPE_STRUCT || ret_type.tag == TYPE_UNION ||
                                               (ret_type.tag == TYPE_USER_0 && zero_cc_type_is_vector(&ret_type)));
                        fn->ret_struct_sz = ret_type.size;
                        fn->is_prototype = true;
                    }
                    /* GNU `__asm("sym")` label on this declarator: rename the
                     * emitted symbol for every record of that name (a later
                     * definition may have registered the record first). */
                    zero_cc_fn_set_asm_name(c, vname, decl.asm_name);
                    /* C89 mixed declarator list: `float fx (), inita (), a, b, c;`
                     * - function declarators and variables share one
                     * declaration.  When more declarators follow the `)`,
                     * parse them (functions become prototypes, variables
                     * become locals) and chain the decl nodes. */
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                        ASTRef list_head = func_ref;
                        ASTRef list_tail = func_ref;
                        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                            c->lex.token_pos++;
                            ZeroCCDeclarator md;
                            zero_cc_declarator_init(&md);
                            if (!zero_cc_parse_declarator(c, arena, ctx, &md, false) || !md.name ||
                                !zero_cc_declarator_validate(c, &md)) {
                                *out_ref = AST_NULL; return true;
                            }
                            if (zero_cc_declarator_is_function(&md)) {
                                ZeroCCType mret = zero_cc_declarator_apply_return(&md, base_ret);
                                const ZeroCCDeclaratorChunk *mfc = zero_cc_declarator_get_function_chunk(&md);
                                if (!mfc) mfc = &md.stack[0];
                                TypeInfo *mret_ti = zero_cc_type_to_typeinfo(ctx->perm_arena, mret);
                                TypeInfo *mfn_ti = type_function(ctx->perm_arena, mret_ti,
                                    mfc->param_count > 0 ? (TypeInfo **)mfc->param_tis : NULL,
                                    mfc->param_count, mfc->is_variadic);
                                mfn_ti->details.function.is_prototype = mfc->has_prototype;
                                ASTRef mref = zero_cc_ast_alloc_node(arena, NODE_DECL);
                                ZeroCCASTNode *mn = zero_cc_ast_get(arena, mref);
                                mn->line = line; mn->col = col;
                                mn->s.str = zero_cc_intern_string(c, md.name);
                                mn->s_len = strlen(md.name);
                                mn->flags |= NODE_FLAG_FUNC_PROTO;
                                mn->left = mfc->param_list;
                                mn->right = AST_NULL;
                                decl_node_set_type(ctx, mn, mfn_ti);
                                if (!zero_cc_find_function(c, md.name) &&
                                    c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
                                    ZeroCCFunction *mfn = &c->syms.functions[c->syms.function_count++];
                                    snprintf(mfn->name, sizeof(mfn->name), "%s", md.name);
                                    mfn->text_offset = 0;
                                    mfn->return_type = mret;
                                    mfn->returns_struct = (mret.tag == TYPE_STRUCT ||
                                                           mret.tag == TYPE_UNION);
                                    mfn->ret_struct_sz = mret.size;
                                    mfn->is_prototype = true;
                                }
                                zero_cc_fn_set_asm_name(c, md.name, md.asm_name);
                                ZeroCCASTNode *tn = zero_cc_ast_get(arena, list_tail);
                                if (tn) tn->next = mref;
                                list_tail = mref;
                                continue;
                            }
                            ZeroCCType mtype = zero_cc_declarator_apply(&md, base_ret);
                            TypeInfo *mti = zero_cc_type_to_typeinfo(ctx->perm_arena, mtype);
                            ZeroCCSym *msym = zero_cc_add_local(c, md.name, mtype);
                            if (!msym) {
                                diag_report_error_at_token(c,
                                    "out of memory allocating local variable '%s'", md.name);
                                *out_ref = AST_NULL; return true;
                            }
                            if (md.asm_name[0]) {
                                snprintf(msym->asm_name, sizeof(msym->asm_name), "%s", md.asm_name);
                            }
                            if (is_static_local) zero_cc_static_local_register(c, msym);
                            ASTRef mref = zero_cc_ast_alloc_node(arena, NODE_DECL);
                            ZeroCCASTNode *mn = zero_cc_ast_get(arena, mref);
                            mn->line = line; mn->col = col;
                            mn->s.str = zero_cc_intern_string(c, md.name);
                            mn->s_len = strlen(md.name);
                            mn->aux.step = (uint32_t)((size_t)(msym - c->loc.syms)) + 1;
                            decl_node_set_type(ctx, mn, mti);
                            if (c->lex.token_pos < c->lex.token_count &&
                                c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN) {
                                c->lex.token_pos++;
                                mn->left = parse_assignment_ast(c, arena);
                            }
                            ZeroCCASTNode *tn = zero_cc_ast_get(arena, list_tail);
                            if (tn) tn->next = mref;
                            list_tail = mref;
                        }
                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
                            c->lex.token_pos++;
                        }
                        *out_ref = list_head; return true;
                    }
                    *out_ref = func_ref; return true;
                }
            } else {
                /* Not a function: treat as variable declaration */
                if (!zero_cc_declarator_validate(c, &decl)) {
                    *out_ref = AST_NULL; return true;
                }

                bool is_array = zero_cc_declarator_has_array(&decl);
                bool has_any_vla = zero_cc_declarator_has_vla(&decl);
                /* The allocation "count" is the OUTERMOST dimension (VLA
                 * expr, or the constant dim as a NODE_INT): for `int a[2][N]`
                 * the count is 2 and the inner `N` is handled by the type
                 * chain in the lowering. */
                ASTRef vla_dim_expr = AST_NULL;
                int64_t outer_cv = 0;
                if (!has_any_vla || !zero_cc_declarator_outer_dim(&decl, arena, &outer_cv, &vla_dim_expr)) {
                    vla_dim_expr = zero_cc_declarator_vla_dim_expr(&decl);
                }

                ZeroCCType base_decl = has_anon_struct ? anon_struct_type :
                    (has_typeof_base ? typeof_base_type : zero_cc_resolve_base_type(c, type_tok, c->lex.tokens[type_start_pos].str_val));
                if (decl_is_long_long) {
                    base_decl = zero_cc_type_int64(), base_decl.long_rank = !zc_long_is_32(c);
                }
                if (decl_is_long_double && base_decl.tag == TYPE_DOUBLE && !zc_long_double_is_double(c)) {
                    base_decl = zero_cc_type_long_double();
                }
                if (suffix_complex && !zero_cc_type_is_complex(&base_decl)) {
                    zc_reject_complex_decimal(c, &base_decl);
                    base_decl = zero_cc_type_complex(&base_decl);
                }
                if (decl_is_signed && base_decl.is_plain_char) {
                    base_decl.tag = TYPE_INT8;
                    base_decl.is_plain_char = false;
                }
                if (decl_is_unsigned) {
                    base_decl.is_plain_char = false;
                    if (base_decl.tag == TYPE_INT8) base_decl.tag = TYPE_UINT8;
                    else if (base_decl.tag == TYPE_INT16) base_decl.tag = TYPE_UINT16;
                    else if (base_decl.tag == TYPE_INT32) base_decl.tag = TYPE_UINT32;
                    else if (base_decl.tag == TYPE_INT64) base_decl.tag = TYPE_UINT64;
                    else if (base_decl.tag == TYPE_INT128) base_decl.tag = TYPE_UINT128;
                }
                base_decl.is_const |= is_const;
                base_decl.is_volatile |= is_volatile;
                /* An atomic typedef already qualifies the base. Declarator
                 * stars wrap that qualified type; they do not replace it. */
                base_decl.is_atomic |= is_atomic;
                zero_cc_type_atomic_complex_align(&base_decl);
                if (vec_attr_size > 0) {
                    base_decl = zero_cc_type_vector(&base_decl, vec_attr_size);
                }
                if (align_attr_val > 0) {
                    /* GNU aligned(N): raise the type's alignment to N (C:
                     * sizeof must then be a multiple of N). For struct/union
                     * types the canonical size/align live in the registry
                     * entry, so mutate it there (all later uses of the type
                     * see the padded size) and refresh the local copy. */
                    if (base_decl.tag == TYPE_STRUCT || base_decl.tag == TYPE_UNION) {
                        ZeroCCType *st = zero_cc_find_struct(c, base_decl.struct_name);
                        if (!st) st = zero_cc_find_typedef(c, base_decl.struct_name);
                        if (st && align_attr_val > st->align) {
                            st->align = align_attr_val;
                            if (st->size < align_attr_val) st->size = align_attr_val;
                            if ((st->size % align_attr_val) != 0) {
                                st->size = (st->size + align_attr_val - 1) / align_attr_val * align_attr_val;
                            }
                            base_decl = *st;
                        }
                    } else if (align_attr_val > base_decl.align) {
                        base_decl.align = align_attr_val;
                        if (base_decl.size < align_attr_val) base_decl.size = align_attr_val;
                        if ((base_decl.size % align_attr_val) != 0) {
                            base_decl.size = (base_decl.size + align_attr_val - 1) / align_attr_val * align_attr_val;
                        }
                    }
                }

                ZeroCCType decl_type = zero_cc_declarator_apply(&decl, base_decl);
                zc_adopt_vm_typedef(arena, &decl_type, &has_any_vla, &vla_dim_expr);
                /* C99 6.7.2.1: objects cannot have function type
                 * (e.g. `func f;` with `typedef int func(void);`). */
                if (decl_type.is_func) {
                    diag_report_error_at_token(c, "cannot declare variable '%s' with function type", vname);
                    *out_ref = AST_NULL; return true;
                }

                /* C99 6.7.9: an unsized array's outermost dimension is
                 * inferred from its initializer. Measure it (without
                 * consuming tokens) BEFORE zero_cc_add_local so the stack
                 * slot and the static-local data reservation are sized to
                 * the real object (not the 8-byte minimum), preventing the
                 * per-call mirror from overflowing into a neighbour. */
                if (is_array && !has_any_vla &&
                    decl_type.tag == TYPE_ARRAY && decl_type.array_len == 0 &&
                    c->lex.token_pos < c->lex.token_count &&
                    c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN &&
                    decl_type.base) {
                    size_t pre_count = 0;
                    size_t pre_sz = zero_cc_measure_array_init_at(
                        c, decl_type.base, c->lex.token_pos + 1, &pre_count);
                    if (pre_sz > 0) {
                        decl_type.array_len = (decl_type.base->size > 0) ?
                            (pre_sz / decl_type.base->size) : pre_sz;
                        decl_type.size = pre_sz;
                    }
                }

                zc_require_complete_object(c, &decl_type, vname);
                TypeInfo *decl_ti = zero_cc_type_to_typeinfo(ctx->perm_arena, decl_type);
                int32_t prev_frame = c->loc.stack_frame;
                ZeroCCSym *sym = zero_cc_add_local(c, vname = zc_hide_decl_name(c, c->lex.token_pos, vname), decl_type);
                if (!sym) { diag_report_error_at_token(c, "out of memory allocating local variable '%s'", vname);
                    *out_ref = AST_NULL; return true; }
                const size_t sym_slot = (size_t)(sym - c->loc.syms); /* init parse may realloc c->loc.syms */
                if (decl.asm_name[0]) {
                    snprintf(sym->asm_name, sizeof(sym->asm_name), "%s", decl.asm_name);
                }
                /* C11 6.7.5: `_Alignas(N)` on a declaration sets the
                 * object's alignment without changing its size (the frame
                 * slot is already aligned via decl_align_spec inside
                 * zero_cc_add_local; the GNU aligned(N) attribute path
                 * (align_attr_val) instead pads the type size). N > 16 is
                 * guaranteed by the runtime SP realign prologue at lowering
                 * (zero_cc_lower_ast); the type records the full N. */
                if (c11_align_spec > 0 && c11_align_spec > sym->type.align) {
                    sym->type.align = (int)c11_align_spec;
                }
                if (is_extern) {
                    sym->is_extern = true;
                    sym->stack_offset = 0;
                    c->loc.stack_frame = prev_frame;
                    ZeroCCFunction *prev_fn = zero_cc_find_function(c, vname);
                    if (prev_fn && prev_fn->is_object && prev_fn->return_type.size > decl_type.size) {
                        decl_type = prev_fn->return_type;
                        sym->type = decl_type;
                        decl_ti = zero_cc_type_to_typeinfo(ctx->perm_arena, decl_type);
                    }
                    for (int si = (int)c->loc.count - 2; si >= 0; si--) {
                        if (c->loc.syms[si].is_extern && strcmp(c->loc.syms[si].name, vname) == 0) {
                            if (c->loc.syms[si].type.size > decl_type.size) {
                                decl_type = c->loc.syms[si].type;
                                sym->type = decl_type;
                                decl_ti = zero_cc_type_to_typeinfo(ctx->perm_arena, decl_type);
                            }
                            break;
                        }
                    }
                    if (!find_global_var(c, vname) && !prev_fn && c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
                        ZeroCCFunction *fn = &c->syms.functions[c->syms.function_count++];
                        fn->text_offset = 0;
                        snprintf(fn->name, sizeof(fn->name), "%s", vname);
                        fn->return_type = decl_type;
                        fn->is_external = true;
                        fn->is_prototype = true;
                        fn->is_object = true;
                    }
                }

                /* Sprint 37: static local — the object lives in the data
                 * section; the stack slot is a per-call mirror (see the
                 * zero_cc_static_local_register docs). */
                if (is_static_local) {
                    if (has_any_vla) {
                        diag_report_error_at_token(c,
                            "VLA '%s' cannot have static storage duration", vname);
                        *out_ref = AST_NULL; return true;
                    }
                    zero_cc_static_local_register(c, sym);
                }

                ASTRef decl_ref = zero_cc_ast_alloc_node(arena, NODE_DECL);
                ZeroCCASTNode *dn = zero_cc_ast_get(arena, decl_ref);
                dn->line = line;
                dn->col = col;
                dn->s.str = zero_cc_intern_string(c, vname);
                dn->s_len = strlen(dn->s.str);
                dn->cleanup_fn = cleanup;
                if (cleanup && (is_extern || is_static_local || is_thread_local || is_register ||
                                has_any_vla || defines_vla_struct || auto_deduce)) {
                    diag_report_error_at_token(c, "cleanup requires a fixed-size automatic object with an explicit type");
                    dn->cleanup_fn = NULL;
                }
                if (dn->cleanup_fn && !arena->first_cleanup_decl) arena->first_cleanup_decl = decl_ref;
                /* Stash the exact local symbol for lowering: sibling blocks
                 * may legally reuse the name, and by-name lookup is
                 * latest-wins, so type-dependent initializers must resolve
                 * the symbol of this declaration (see lowering_local_sym). */
                if (sym) dn->aux.step = (uint32_t)((size_t)(sym - c->loc.syms)) + 1;
                zc_decl_note_vla(dn, &decl_type, has_any_vla, vla_dim_expr);
                if (defines_vla_struct) {
                    /* This declaration DEFINES the VLA struct: the lowering
                     * captures the member dimensions at definition time. */
                    dn->flags |= NODE_DECL_VLA_STRUCT_DEF;
                }

                /* Attach type to AST node for semantic analysis */
                decl_node_set_type(ctx, dn, decl_ti);
                if (auto_deduce) {
                    dn->flags |= NODE_DECL_AUTO_DEDUCE;
                }

                /* C99 §6.7.8 p3: VLA shall not have an initializer */
                if ((dn->flags & NODE_DECL_IS_VLA) != 0) {
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN) {
                        diag_report_error_at_token(c,
                            "variable length array '%s' cannot be initialized", dn->s.str);
                        *out_ref = AST_NULL; return true;
                    }
                }

                /* Optional initializer: = expr or = { ... } */
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN) {
                    zc_enter_local_init(c, sym, is_constexpr); /* past `=` */
                    if (sym->is_static_local) {
                        /* Sprint 37: constant-literal initializers are baked
                         * into the data section at parse time. The initializer
                         * is deliberately NOT attached to the AST: the value
                         * arrives via the prologue mirror load, and running
                         * the initializer in the body would reset the static
                         * on every call (the original bug). */
                        if (!zero_cc_static_local_patch_init(c, sym)) {
                            diag_report_error_at_token(c,
                                "static local '%s' initializer must be a constant expression", vname);
                            while (c->lex.token_pos < c->lex.token_count &&
                                   c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                        }
                    } else {
                    /* C11 6.7.9p13: a whole-string initializer for a
                     * fixed-size char/wchar_t array that is too short is truncated
                     * (the excess characters AND the terminating NUL are
                     * dropped).  Warn like GCC's
                     * "initializer-string for array of 'char' is too long". */
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STRING &&
                        decl_type.tag == TYPE_ARRAY && decl_type.array_len > 0 && decl_type.base &&
                        ((decl_type.base->tag == TYPE_INT8 || decl_type.base->tag == TYPE_UINT8) ||
                         zc_matches_string_units(decl_type.base->tag, zc_token_string_width(&c->lex.tokens[c->lex.token_pos])))) {
                        size_t width = zc_token_string_width(&c->lex.tokens[c->lex.token_pos]);
                        size_t need = zero_cc_token_str_len(&c->lex.tokens[c->lex.token_pos]) + (width == 2 ? 0 : width);
                        size_t esz  = (decl_type.base->size > 0) ? decl_type.base->size : 1;
                        if (need > decl_type.array_len * esz) {
                            diag_report_warning_at_token(c,
                                "initializer-string for array of %s is too long",
                                width == 2 ? "char16_t" : width == 4 ? "wchar_t" : (decl_type.base->tag == TYPE_UINT8 ? "unsigned char" : "char"));
                        }
                    }
                    ASTRef init_val = AST_NULL;
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
                        /* Brace-enclosed / designated initializer: struct Point p = { .x = 10 }; */
                        size_t elem_count = 0;
                        size_t decl_init_cursor = 0;
                        ASTRef head_expr = parse_brace_init_list_ast(c, arena, decl_type, 0,
                                                                     &decl_init_cursor, &elem_count); sym = &c->loc.syms[sym_slot];
                        if (decl_type.tag == TYPE_ARRAY && decl_type.array_len == 0 && elem_count > 0) {
                            /* C99 6.7.9: infer the outermost dimension.  The
                             * flattened brace list holds LEAF nodes; an element
                             * may span several leaves (char rows, struct
                             * members), so divide by the leaves-per-element. */
                            size_t total_leaves = (decl_init_cursor > elem_count) ? decl_init_cursor : elem_count;
                            size_t inferred_len = total_leaves;
                            if (decl_type.base) {
                                size_t per_leaf = zc_init_base_leaf_count(decl_type.base);
                                if (per_leaf > 1 && total_leaves >= per_leaf) {
                                    inferred_len = (total_leaves + per_leaf - 1) / per_leaf;
                                }
                            }
                            decl_type.array_len = inferred_len;
                            if (decl_type.base && decl_type.base->size > 0) {
                                decl_type.size = decl_type.base->size * inferred_len;
                            }
                            if (sym) {
                                sym->type.array_len = inferred_len;
                                if (sym->type.base && sym->type.base->size > 0) {
                                    sym->type.size = sym->type.base->size * inferred_len;
                                }
                            }
                            if (decl_ti && decl_ti->kind == TYPE_KIND_ARRAY) {
                                decl_ti->details.array.count = inferred_len;
                            }
                        }
                        ASTRef comp_ref = zero_cc_ast_alloc_node(arena, NODE_COMPOUND_LIT);
                        ZeroCCASTNode *cn = zero_cc_ast_get(arena, comp_ref);
                        cn->left = head_expr;
                        if (sym) {
                            cn->s.str = zero_cc_intern_string(c, sym->name);
                            cn->s_len = strlen(sym->name);
                            cn->aux.step = (uint32_t)((size_t)(sym - c->loc.syms)) + 1;
                        }
                        init_val = comp_ref;
                    } else {
                        init_val = parse_assignment_ast(c, arena); sym = &c->loc.syms[sym_slot];
                    }
                    dn = zero_cc_ast_get(arena, decl_ref);
                    if (dn) dn->left = init_val;
                    if (sym && init_val != AST_NULL) {
                        ZeroCCASTNode *in = zero_cc_ast_get(arena, init_val);
                        while (in && (in->tag == NODE_UNOP && (in->aux.op == TK_AMP || in->aux.op == TK_STAR))) {
                            in = zero_cc_ast_get(arena, in->left);
                        }
                        if (in && in->tag == NODE_IDENT && in->s.str) {
                            snprintf(sym->fn_target_name, sizeof(sym->fn_target_name), "%s", in->s.str);
                        }
                    }
                    } /* !is_static_local */
                }

                if (sym->is_static_local &&
                    c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
                    c->lex.token_pos++;
                    *out_ref = decl_ref; return true;
                }

                ASTRef head_decl = decl_ref;
                ASTRef tail_decl = decl_ref;

                while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                    c->lex.token_pos++; /* consume ',' */
                    skip_c23_attributes(c);
                    ZeroCCDeclarator next_decl;
                    zero_cc_declarator_init(&next_decl);
                    if (!zero_cc_parse_declarator(c, arena, ctx, &next_decl, false) || !next_decl.name) {
                        break;
                    }
                    skip_c23_attributes(c);
                    const char *next_cleanup = cleanup_default;
                    zero_cc_parse_cleanup_attr(c, &next_cleanup);
                    if (!zero_cc_declarator_validate(c, &next_decl)) {
                        *out_ref = AST_NULL; return true;
                    }

                    const char *next_vname = next_decl.name;
                    /* An inline anonymous struct/union (`union { ... } a, b;`)
                     * must give EVERY comma declarator the defined type -
                     * falling through to zero_cc_resolve_base_type with the
                     * keyword token as the "name" typed the second
                     * declarator as long (and, after the incomplete-tag
                     * materialization, as an empty union: c-torture
                     * execute/bswap-1.c, cbrt.c segfaulted in AOT). */
                    ZeroCCType next_base = has_anon_struct ? anon_struct_type :
                        (has_typeof_base ? typeof_base_type : zero_cc_resolve_base_type(c, type_tok, c->lex.tokens[type_start_pos].str_val));
                    if (decl_is_long_long) {
                        next_base = zero_cc_type_int64(), next_base.long_rank = !zc_long_is_32(c);
                    }
                    /* Sprint 445: `long double a, b[3], *p;` - every comma
                     * declarator is long double, not a plain 8-byte double. */
                    if (decl_is_long_double && next_base.tag == TYPE_DOUBLE && !zc_long_double_is_double(c)) {
                        next_base = zero_cc_type_long_double();
                    }
                    /* C99 6.7.2.3 suffix complex applies to every
                     * comma declarator: `double _Complex a, b;`. */
                    if (suffix_complex && !zero_cc_type_is_complex(&next_base)) {
                        zc_reject_complex_decimal(c, &next_base);
                        next_base = zero_cc_type_complex(&next_base);
                    }
                    if (decl_is_signed && next_base.is_plain_char) {
                        next_base.tag = TYPE_INT8;
                        next_base.is_plain_char = false;
                    }
                    if (decl_is_unsigned) {
                        next_base.is_plain_char = false;
                        if (next_base.tag == TYPE_INT8) next_base.tag = TYPE_UINT8;
                        else if (next_base.tag == TYPE_INT16) next_base.tag = TYPE_UINT16;
                        else if (next_base.tag == TYPE_INT32) next_base.tag = TYPE_UINT32;
                        else if (next_base.tag == TYPE_INT64) next_base.tag = TYPE_UINT64;
                        else if (next_base.tag == TYPE_INT128) next_base.tag = TYPE_UINT128;
                    }
                    next_base.is_const |= is_const;
                    next_base.is_volatile |= is_volatile;
                    next_base.is_atomic |= is_atomic;
                    if (vec_attr_size > 0) {
                        next_base = zero_cc_type_vector(&next_base, vec_attr_size);
                    }

                    ZeroCCType next_type = zero_cc_declarator_apply(&next_decl, next_base);
                    bool nhas_any_vla = zero_cc_declarator_has_vla(&next_decl);
                    ASTRef nvla_dim_expr = AST_NULL;
                    int64_t nouter_cv = 0;
                    if (nhas_any_vla) {
                        if (!zero_cc_declarator_outer_dim(&next_decl, arena, &nouter_cv, &nvla_dim_expr)) {
                            nvla_dim_expr = zero_cc_declarator_vla_dim_expr(&next_decl);
                        }
                    } else {
                        nvla_dim_expr = zero_cc_declarator_vla_dim_expr(&next_decl);
                    }
                    zc_adopt_vm_typedef(arena, &next_type, &nhas_any_vla, &nvla_dim_expr);

                    /* C99 6.7.9: an unsized array's outermost dimension is
                     * inferred from its initializer (the mirror of the
                     * first-declarator pre-measure above) - it must run
                     * BEFORE zero_cc_add_local so the stack slot is sized
                     * to the real object.  Without it, `char l1[] = "ll",
                     * l2[] = "mm";` sized l2 as char[0] and the whole-string
                     * initializer copied nothing (Sprint 123: the local
                     * half of the multi-declarator initializer drop). */
                    if (!nhas_any_vla && next_type.tag == TYPE_ARRAY &&
                        next_type.array_len == 0 &&
                        c->lex.token_pos < c->lex.token_count &&
                        c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN &&
                        next_type.base) {
                        size_t npre_count = 0;
                        size_t npre_sz = zero_cc_measure_array_init_at(
                            c, next_type.base, c->lex.token_pos + 1, &npre_count);
                        if (npre_sz > 0) {
                            next_type.array_len = (next_type.base->size > 0) ?
                                (npre_sz / next_type.base->size) : npre_sz;
                            next_type.size = npre_sz;
                        }
                    }
                    zc_require_complete_object(c, &next_type, next_vname);
                    TypeInfo *next_ti = zero_cc_type_to_typeinfo(ctx->perm_arena, next_type);
                    int32_t prev_next_frame = c->loc.stack_frame;
                    ZeroCCSym *next_sym = zero_cc_add_local(c, next_vname = zc_hide_decl_name(c, c->lex.token_pos, next_vname), next_type);
                    if (!next_sym) {
                        diag_report_error_at_token(c, "out of memory allocating local variable '%s'", next_vname);
                        *out_ref = AST_NULL; return true;
                    }
                    /* Initializer parsing can add locals and realloc c->loc.syms:
                     * keep the slot and refresh next_sym after each parse. */
                    const size_t next_slot = (size_t)(next_sym - c->loc.syms);
                    if (next_decl.asm_name[0]) {
                        snprintf(next_sym->asm_name, sizeof(next_sym->asm_name), "%s", next_decl.asm_name);
                    }
                    if (c11_align_spec > 0 && c11_align_spec > next_sym->type.align) {
                        next_sym->type.align = (int)c11_align_spec; /* C11 _Alignas (align only) */
                    }
                    if (is_static_local && !nhas_any_vla) {
                        /* Sprint 37: each comma declarator of a static
                         * declaration gets its own data object + mirror. */
                        zero_cc_static_local_register(c, next_sym);
                    }
                    if (is_extern) {
                        next_sym->is_extern = true;
                        next_sym->stack_offset = 0;
                        c->loc.stack_frame = prev_next_frame;
                        if (!find_global_var(c, next_vname) && !zero_cc_find_function(c, next_vname) && c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
                            ZeroCCFunction *fn = &c->syms.functions[c->syms.function_count++];
                            fn->text_offset = 0;
                            snprintf(fn->name, sizeof(fn->name), "%s", next_vname);
                            fn->return_type = next_type;
                            fn->is_external = true;
                            fn->is_prototype = true;
                            fn->is_object = true;
                        }
                    }

                    ASTRef next_decl_ref = zero_cc_ast_alloc_node(arena, NODE_DECL);
                    ZeroCCASTNode *next_dn = zero_cc_ast_get(arena, next_decl_ref);
                    next_dn->line = line;
                    next_dn->col = col;
                    next_dn->s.str = next_vname;
                    next_dn->s_len = strlen(next_vname);
                    next_dn->cleanup_fn = next_cleanup;
                    if (next_cleanup && (is_extern || is_static_local || is_thread_local || is_register ||
                                         nhas_any_vla || defines_vla_struct || auto_deduce)) {
                        diag_report_error_at_token(c, "cleanup requires a fixed-size automatic object with an explicit type");
                        next_dn->cleanup_fn = NULL;
                    }
                    if (next_dn->cleanup_fn && !arena->first_cleanup_decl) arena->first_cleanup_decl = next_decl_ref;
                    if (next_sym) next_dn->aux.step = (uint32_t)((size_t)(next_sym - c->loc.syms)) + 1;
                    zc_decl_note_vla(next_dn, &next_type, nhas_any_vla, nvla_dim_expr);

                    /* Attach type to AST node for semantic analysis */
                    decl_node_set_type(ctx, next_dn, next_ti);

                    /* C99 §6.7.8 p3: VLA shall not have an initializer */
                    if ((next_dn->flags & NODE_DECL_IS_VLA) != 0 &&
                        c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN) {
                        diag_report_error_at_token(c,
                            "variable length array '%s' cannot be initialized", next_vname);
                        *out_ref = AST_NULL; return true;
                    }

                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN) {
                        zc_enter_local_init(c, next_sym, is_constexpr);
                        ASTRef next_init = AST_NULL;
                        if (next_sym->is_static_local) {
                            /* Static local: bake into the data section (same
                             * contract as the first declarator - the value
                             * arrives via the prologue mirror load). */
                            if (!zero_cc_static_local_patch_init(c, next_sym)) {
                                diag_report_error_at_token(c,
                                    "static local '%s' initializer must be a constant expression", next_vname);
                                while (c->lex.token_pos < c->lex.token_count &&
                                       c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                            }
                        } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
                            size_t elem_count = 0;
                            size_t next_init_cursor = 0;
                            ASTRef head_expr = parse_brace_init_list_ast(c, arena, next_type, 0,
                                                                         &next_init_cursor, &elem_count);
                            next_sym = &c->loc.syms[next_slot];
                            if (next_type.tag == TYPE_ARRAY && next_type.array_len == 0 && elem_count > 0) {
                                size_t total_leaves = (next_init_cursor > elem_count) ? next_init_cursor : elem_count;
                                size_t inferred_len = total_leaves;
                                if (next_type.base) {
                                    size_t per_leaf = zc_init_base_leaf_count(next_type.base);
                                    if (per_leaf > 1 && total_leaves >= per_leaf) {
                                        inferred_len = (total_leaves + per_leaf - 1) / per_leaf;
                                    }
                                }
                                next_type.array_len = inferred_len;
                                if (next_type.base && next_type.base->size > 0) {
                                    next_type.size = next_type.base->size * inferred_len;
                                }
                                if (next_sym) {
                                    next_sym->type.array_len = inferred_len;
                                    if (next_sym->type.base && next_sym->type.base->size > 0) {
                                        next_sym->type.size = next_sym->type.base->size * inferred_len;
                                    }
                                }
                                if (next_ti && next_ti->kind == TYPE_KIND_ARRAY) {
                                    next_ti->details.array.count = inferred_len;
                                }
                            }
                            ASTRef comp_ref = zero_cc_ast_alloc_node(arena, NODE_COMPOUND_LIT);
                            ZeroCCASTNode *cn = zero_cc_ast_get(arena, comp_ref);
                            cn->left = head_expr;
                            if (next_sym) {
                                cn->s.str = zero_cc_intern_string(c, next_sym->name);
                                cn->s_len = strlen(next_sym->name);
                                cn->aux.step = (uint32_t)((size_t)(next_sym - c->loc.syms)) + 1;
                            }
                            next_init = comp_ref;
                        } else {
                            next_init = parse_assignment_ast(c, arena);
                            next_sym = &c->loc.syms[next_slot];
                        }
                        next_dn = zero_cc_ast_get(arena, next_decl_ref);
                        if (next_dn) next_dn->left = next_init;
                        if (next_sym && next_init != AST_NULL) {
                            ZeroCCASTNode *in = zero_cc_ast_get(arena, next_init);
                            while (in && (in->tag == NODE_UNOP && (in->aux.op == TK_AMP || in->aux.op == TK_STAR))) {
                                in = zero_cc_ast_get(arena, in->left);
                            }
                            if (in && in->tag == NODE_IDENT && in->s.str) {
                                snprintf(next_sym->fn_target_name, sizeof(next_sym->fn_target_name), "%s", in->s.str);
                            }
                        }
                    }

                    ZeroCCASTNode *tail_node = zero_cc_ast_get(arena, tail_decl);
                    if (tail_node) tail_node->next = next_decl_ref;
                    tail_decl = next_decl_ref;
                }

                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
                    c->lex.token_pos++;
                } else {
                    diag_report_error_at_token(c, "expected ';' after declaration of '%s'", vname);
                    *out_ref = AST_NULL; return true;
                }
                *out_ref = head_decl; return true;
            }
        } else {
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
                c->lex.token_pos++;
            }
            /* Struct definition with no declarator
             * (`struct s { char b[n]; } __attribute__((packed));`):
             * emit a synthetic definition node so the lowering captures
             * the VLA member dimensions at definition time (GCC
             * semantics). */
            if (defines_vla_struct) {
                ASTRef def_ref = zero_cc_ast_alloc_node(arena, NODE_DECL);
                ZeroCCASTNode *dfn = zero_cc_ast_get(arena, def_ref);
                dfn->flags |= NODE_DECL_VLA_STRUCT_DEF;
                dfn->s.str = zero_cc_intern_string(c, defines_vla_struct_tag);
                dfn->s_len = strlen(dfn->s.str);
                *out_ref = def_ref;
                return true;
            }
            *out_ref = AST_NULL; return true;
        }

    }

    c->lex.token_pos = decl_save_pos;
    return false;
}

