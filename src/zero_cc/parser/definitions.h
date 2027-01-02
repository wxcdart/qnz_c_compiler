/* Type Definitions: typedef struct, typedef enum, standalone enum, scalar typedef */
#ifndef ZERO_CC_PARSER_DEFINITIONS_H
#define ZERO_CC_PARSER_DEFINITIONS_H

#include "zero_cc/types/types.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/parser/const_eval.h"
#include "zero_cc/parser/zero_cc_declarator_stack.h"

/* Forward declaration */
#include "zero_cc/parser/decl_enum.h"
#include "zero_cc/parser/decl_struct.h"

/* Keep qualified aggregate typedefs out of the scalar typedef parser,
 * without reclassifying the distinct _Atomic(T) spelling. */
static inline bool zc_typedef_has_aggregate_base(const ZeroCCCompiler *c, size_t pos) {
    while (pos < c->lex.token_count) {
        ZeroCCTokType t = c->lex.tokens[pos].type;
        if (t != TK_ATOMIC && t != TK_CONST && t != TK_VOLATILE && t != TK_RESTRICT)
            return t == TK_STRUCT || t == TK_UNION;
        pos++;
    }
    return false;
}

static inline ZeroCCType zc_apply_function_typedef_suffix(
    ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCType result);

/* Typedef or Standalone Struct/Union Definition */
/* An initializer that is a file-scope array name, optionally `+ N`: the
 * array decays to an element address.  Returns NULL for any other shape. */
static inline ZeroCCGlobalVar *zc_global_array_element(ZeroCCCompiler *c, size_t *end, size_t *addend) {
    size_t pos = c->lex.token_pos;
    if (pos + 1 >= c->lex.token_count || c->lex.tokens[pos].type != TK_IDENT) return NULL;
    ZeroCCGlobalVar *gv = find_global_var(c, c->lex.tokens[pos++].str_val);
    if (!gv || gv->type.tag != TYPE_ARRAY || !gv->type.base) return NULL;
    *addend = 0;
    if (pos + 2 < c->lex.token_count && c->lex.tokens[pos].type == TK_PLUS &&
        c->lex.tokens[pos + 1].type == TK_NUM) {
        *addend = (size_t)c->lex.tokens[pos + 1].num_val * gv->type.base->size;
        pos += 2;
    }
    if (c->lex.tokens[pos].type != TK_COMMA && c->lex.tokens[pos].type != TK_SEMI) return NULL;
    *end = pos;
    return gv;
}

static inline void zero_cc_stmt_typedef_struct(ZeroCCCompiler *c, ZeroCCASTArena *arena) {
    /* Sprint 68: storage-class prefixes on file-scope struct/union
     * definitions with declarators: `static struct S { ... } u;`,
     * `const static union { ... } v;`.  The specifiers may interleave in
     * any order (C99 6.7.1); `static` makes the variable internal-linkage.
     * (Qualifiers on the variable itself are ignored.) */
    bool st_is_static = false;
    for (int sc = 0; sc < 8 && c->lex.token_pos < c->lex.token_count; sc++) {
        ZeroCCTokType st = c->lex.tokens[c->lex.token_pos].type;
        if (st == TK_STATIC) { st_is_static = true; c->lex.token_pos++; }
        else if (st == TK_INLINE || st == TK_CONST || st == TK_VOLATILE || st == TK_RESTRICT) c->lex.token_pos++;
        else break;
    }
    bool is_typedef = false, td_atomic = false;
    if (c->lex.tokens[c->lex.token_pos].type == TK_TYPEDEF) {
        is_typedef = true;
        c->lex.token_pos++; /* consume TK_TYPEDEF */
        while (c->lex.token_pos < c->lex.token_count &&
               (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
                c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT ||
                c->lex.tokens[c->lex.token_pos].type == TK_ATOMIC ||
                (c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                 strcmp(c->lex.tokens[c->lex.token_pos].str_val, "__zc_aligned__") == 0))) {
            if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                size_t dummy_align = 0;
                (void)zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &dummy_align);
            } else {
                if (c->lex.tokens[c->lex.token_pos].type == TK_ATOMIC) td_atomic = true;
                c->lex.token_pos++;
            }
        }
    }
    bool is_union = (c->lex.tokens[c->lex.token_pos].type == TK_UNION);
    if (c->lex.tokens[c->lex.token_pos].type == TK_STRUCT || is_union) {
        c->lex.token_pos++;
        skip_c23_attributes(c);
        /* GNU aligned(N) between the tag keyword and the tag name:
         * `struct __attribute__((aligned(4))) S { ... };` (the alignment
         * usually matches the natural alignment; consume the marker). */
        {
            size_t probe = 0;
            while (zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) { /* skip */ }
        }
        skip_c23_attributes(c);
        /* GNU __attribute__((packed)) between the keyword and the tag
         * (preprocessor marker __zc_packed__): `struct __attribute__((packed)) S`. */
        bool packed_attr = zero_cc_consume_packed_attr(c);
        char st_name[128] = "";
        if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
            snprintf(st_name, sizeof(st_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
            c->lex.token_pos++;
        }
        skip_c23_attributes(c);
        packed_attr |= zero_cc_consume_packed_attr(c);
        if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
            if (packed_attr) c->pend.struct_packed = true;
            ZeroCCType st = zero_cc_parse_struct_body(c, is_union);
            /* GNU aligned(N) trailing the struct body:
             * `struct x { ... } __attribute__((aligned(32))) X;`
             * (preprocessor marker __zc_aligned__(N)). Raise the struct's
             * alignment and pad its size to a multiple of N before the
             * tag/alias/typedef registrations so every later use sees it. */
            {
                size_t probe = 0;
                if (zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) {
                    if (probe > st.align) {
                        st.align = probe;
                        if (st.size < probe) st.size = probe;
                        if ((st.size % probe) != 0) st.size = (st.size + probe - 1) / probe * probe;
                    }
                }
            }
            /* GNU `__attribute__((scalar_storage_order("big-endian")))`
             * (preprocessor marker __zc_sso_be__): bit-fields are assigned
             * from the MSB of each allocation unit and the unit's bytes
             * are stored big-endian (c-torture execute/20230630-2/4).
             * Remap the bit offsets (value-domain, from the unit LSB) and
             * flag the members; load/store/initialization byte-swap the
             * unit accordingly. */
            if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                strcmp(c->lex.tokens[c->lex.token_pos].str_val, "__zc_sso_be__") == 0) {
                c->lex.token_pos++;
                size_t si = 0;
                while (si < st.member_count) {
                    ZeroCCStructMember *sm = &st.members[si];
                    if (!sm->is_bitfield) { si++; continue; }
                    size_t unit_off = sm->offset;
                    int unit_bits = (int)(sm->size * 8);
                    int used = 0;
                    while (si < st.member_count) {
                        ZeroCCStructMember *mm = &st.members[si];
                        if (!mm->is_bitfield || mm->offset != unit_off) break;
                        int w = mm->bit_width;
                        if (w > 0 && used > 0 && used + w > unit_bits) break;
                        mm->bit_offset = (uint8_t)(unit_bits - used - w);
                        mm->sso_be = true;
                        mm->sso_unit = (uint8_t)sm->size;
                        used += w;
                        si++;
                    }
                }
            }
            if (st_name[0] != '\0') {
                snprintf(st.struct_name, sizeof(st.struct_name), "%s", st_name);
                zero_cc_register_struct(c, st_name, st);
                /* Forward typedefs of this tag (typedef struct S S;) hold
                 * incomplete snapshots; refresh them with the definition. */
                zero_cc_sync_typedefs_with_struct(c, st_name, &st);
                zero_cc_sync_globals_with_struct(c, st_name, &st);
            }
            /* Declarators follow the definition (C99 6.7.2.1).  The first
             * declarator may begin with `*` (pointer to an anonymous
             * struct: `struct { ... } *p;`; typedef: `typedef struct x
             * { ... } *tree;`). */
            /* Sprint 68: a storage class may sit in the declarator:
             * `struct a { ... } static g = {9, 5};` (C99 6.7.4).  Probe
             * past a short specifier run when an identifier/pointer
             * follows, and consume it.  Sprint 72: `extern`/`__thread` in
             * the declarator too (`struct S { ... } extern __thread a;`,
             * c-torture compile/pr78694). */
            bool dcl_is_static = false;
            bool dcl_is_extern = false;
            {
                size_t sc_probe = c->lex.token_pos;
                for (int k = 0; k < 6 && sc_probe < c->lex.token_count; k++) {
                    ZeroCCTokType pk = c->lex.tokens[sc_probe].type;
                    if (pk == TK_STATIC || pk == TK_INLINE ||
                        pk == TK_CONST || pk == TK_VOLATILE ||
                        pk == TK_EXTERN || pk == TK_THREAD_LOCAL) sc_probe++;
                    else break;
                }
                if (sc_probe > c->lex.token_pos && sc_probe < c->lex.token_count &&
                    (c->lex.tokens[sc_probe].type == TK_IDENT ||
                     (c->lex.tokens[sc_probe].type == TK_STAR &&
                      sc_probe + 1 < c->lex.token_count &&
                      c->lex.tokens[sc_probe + 1].type == TK_IDENT))) {
                    while (c->lex.token_pos < sc_probe) {
                        if (c->lex.tokens[c->lex.token_pos].type == TK_STATIC) dcl_is_static = true;
                        if (c->lex.tokens[c->lex.token_pos].type == TK_EXTERN) dcl_is_extern = true;
                        c->lex.token_pos++;
                    }
                }
            }
            bool dcl_star = (c->lex.tokens[c->lex.token_pos].type == TK_STAR &&
                             c->lex.token_pos + 1 < c->lex.token_count &&
                             c->lex.tokens[c->lex.token_pos + 1].type == TK_IDENT);
            if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT || dcl_star) {
                int dcl_ptr_depth = 0;
                while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
                    dcl_ptr_depth++;
                    c->lex.token_pos++;
                    while (c->lex.token_pos < c->lex.token_count &&
                           (c->lex.tokens[c->lex.token_pos].type == TK_CONST || c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE)) {
                        c->lex.token_pos++;
                    }
                }
                if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_IDENT) {
                    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                    return;
                }
                char alias[128];
                snprintf(alias, sizeof(alias), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                c->lex.token_pos++;
                if (is_typedef) {
                    /* typedef struct S {...} name; / typedef struct {...} *name;
                     * Array-suffixed declarators too: `typedef struct T
                     * {...} jb[1];` (the typedef names an ARRAY of T).
                     * Comma declarators allowed: `typedef struct T {...} a, *pa;` */
                    do {
                        if (st.struct_name[0] == '\0') {
                            snprintf(st.struct_name, sizeof(st.struct_name), "%s", alias);
                        }
                        zero_cc_register_struct(c, alias, st);
                        zero_cc_sync_typedefs_with_struct(c, st.struct_name, &st);
                        zero_cc_sync_globals_with_struct(c, st.struct_name, &st);
                        ZeroCCType tt = st;
                        tt.is_atomic |= td_atomic;
                        for (int pd = 0; pd < dcl_ptr_depth; pd++) tt = zero_cc_type_ptr(&tt);
                        /* Array suffixes on the declarator (C99 6.7.5): the
                         * typedef names an array of the (pointer) type. */
                        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                            c->lex.token_pos++;
                            int64_t td = 1;
                            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACKET) {
                                td = zero_cc_eval_const_expr(c);
                            }
                            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                            ZeroCCType elem = tt;
                            tt = zero_cc_type_array(&elem, td);
                        }
                        zero_cc_register_typedef(c, alias, tt);
                        dcl_ptr_depth = 0;
                        if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_COMMA) break;
                        c->lex.token_pos++;
                        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
                            dcl_ptr_depth++;
                            c->lex.token_pos++;
                            while (c->lex.token_pos < c->lex.token_count &&
                                   (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                                    c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
                                    c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT)) {
                                c->lex.token_pos++;
                            }
                        }
                        if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_IDENT) {
                            while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                            return;
                        }
                        snprintf(alias, sizeof(alias), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                        c->lex.token_pos++;
                    } while (1);
                } else {
                    /* C99 6.7.2.1: after a struct/union *definition* an
                     * identifier is a VARIABLE declarator (optionally
                     * comma-separated), not a tag alias:
                     *   struct S { int x; } a, b = { 42 };
                     * (Previously the name was registered as a struct tag
                     * alias and no variable was created - latent bug, the
                     * two-line form `struct S {...}; struct S a;` masked it.) */
                    ZeroCCType vt = st;
                    int vptr_depth = dcl_ptr_depth;
                    for (int pd = 0; pd < vptr_depth; pd++) vt = zero_cc_type_ptr(&vt);
                    int64_t varray_len = 1;
                    int vdim_count = 0;
                    int64_t vdims[8];
                    if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                        while (c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                            c->lex.token_pos++;
                            if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) {
                                /* Unsized `struct S {...} a[] = { ... };`:
                                 * infer the bound from the brace list when
                                 * one follows (c-torture compile/pr38343);
                                 * otherwise it is an error. */
                                int64_t inferred = -1;
                                size_t ub = c->lex.token_pos + 1;
                                if (ub < c->lex.token_count && c->lex.tokens[ub].type == TK_ASSIGN &&
                                    ub + 1 < c->lex.token_count && c->lex.tokens[ub + 1].type == TK_LBRACE) {
                                    size_t q = ub + 2;
                                    int64_t cnt = 0;
                                    int depth = 0;
                                    bool any = false;
                                    bool trailing = false;
                                    while (q < c->lex.token_count) {
                                        ZeroCCTokType qt = c->lex.tokens[q].type;
                                        if (qt == TK_LBRACE) {
                                            if (depth == 0) { any = true; trailing = false; }
                                            depth++;
                                        } else if (qt == TK_RBRACE) {
                                            if (depth == 0) break;
                                            depth--;
                                        } else if (depth == 0) {
                                            if (qt == TK_COMMA) { cnt++; trailing = true; }
                                            else { any = true; trailing = false; }
                                        }
                                        q++;
                                    }
                                    if (any && !trailing) cnt++;
                                    size_t designated = zc_measure_designated_array(c, &vt, ub + 1);
                                    if (designated && designated <= INT64_MAX) cnt = (int64_t)designated;
                                    inferred = (cnt > 0) ? cnt : 1;
                                }
                                if (inferred < 0) {
                                    diag_report_error_at_token(c,
                                        "unsized array of %s with no initializer list is not supported",
                                        is_union ? "union" : "struct");
                                    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                                    return;
                                }
                                int64_t dim = inferred;
                                c->lex.token_pos++;
                                varray_len *= dim;
                                if (vdim_count < 8) vdims[vdim_count++] = dim;
                                continue;
                            }
                            int64_t dim = zero_cc_eval_const_expr(c);
                            if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                            if (dim < 0) dim = 0;
                            varray_len *= dim;
                            if (vdim_count < 8) vdims[vdim_count++] = dim;
                        }
                    }
                    if (dcl_is_extern) {
                        /* Sprint 72: C99 6.7.2.1 + 6.9.2 - `struct S
                         * { ... } extern __thread a;`: the declarator
                         * names an EXTERNAL object: no storage is
                         * reserved, a function-table entry carries the
                         * variable's type (same shape as `extern int x;`;
                         * c-torture compile/pr78694). */
                        ZeroCCType vreg_type = vt;
                        for (int d = vdim_count - 1; d >= 0; d--) {
                            vreg_type = zero_cc_type_array(&vreg_type, (ssize_t)vdims[d]);
                        }
                        do {
                            if (c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
                                ZeroCCFunction *fn = &c->syms.functions[c->syms.function_count++];
                                fn->text_offset = 0; /* External, no code */
                                snprintf(fn->name, sizeof(fn->name), "%s", alias);
                                fn->return_type = vreg_type;
                                fn->is_external = true;
                                fn->is_prototype = true;
                                fn->is_object = true; /* extern variable, not a function */
                            }
                            if (c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN) {
                                /* extern with initializer (C11 inline
                                 * functions): the value is ignored.  Skip
                                 * the initializer expression (balanced
                                 * ()/{} kept out of the comma/semi scan). */
                                c->lex.token_pos++;
                                int dep = 0;
                                while (c->lex.token_pos < c->lex.token_count) {
                                    ZeroCCTokType qt = c->lex.tokens[c->lex.token_pos].type;
                                    if (qt == TK_LPAREN || qt == TK_LBRACE) dep++;
                                    else if (qt == TK_RPAREN || qt == TK_RBRACE) dep--;
                                    else if (dep == 0 && (qt == TK_COMMA || qt == TK_SEMI)) break;
                                    c->lex.token_pos++;
                                }
                            }
                            if (c->lex.token_pos < c->lex.token_count &&
                                c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                                c->lex.token_pos++;
                                while (c->lex.token_pos < c->lex.token_count &&
                                       (c->lex.tokens[c->lex.token_pos].type == TK_STAR ||
                                        c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                                        c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE)) c->lex.token_pos++;
                                if (c->lex.token_pos >= c->lex.token_count ||
                                    c->lex.tokens[c->lex.token_pos].type != TK_IDENT) {
                                    while (c->lex.token_pos < c->lex.token_count &&
                                           c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                                    if (c->lex.token_pos < c->lex.token_count &&
                                        c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                                    break;
                                }
                                snprintf(alias, sizeof(alias), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                                c->lex.token_pos++;
                                continue;
                            }
                            break;
                        } while (1);
                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                        return;
                    }
                    do {
                        size_t elem_size = vt.size > 0 ? vt.size : 8;
                        size_t elem_align = vt.align > 0 ? vt.align : 8;
                        if (elem_align < 8) elem_align = 8;
                        size_t vsize = (size_t)varray_len * elem_size;
                        size_t vpad = (elem_align - (c->out.data_section.length % elem_align)) % elem_align;
                        for (size_t i = 0; i < vpad; i++) zero_cc_emit_u8(&c->out.data_section, 0);
                        size_t var_offset = c->out.data_section.length;
                        bool vhas_init = false;
                        ZeroCCType vreg_type = vt;
                        for (int d = vdim_count - 1; d >= 0; d--) {
                            vreg_type = zero_cc_type_array(&vreg_type, (ssize_t)vdims[d]);
                        }
                        if (c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN) {
                            ZeroCCGlobalVar *ref_array = NULL;
                            size_t ref_end = 0, ref_addend = 0;
                            c->lex.token_pos++;
                            vhas_init = true;
                            zc_check_static_init(c, false);
                            if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
                                /* C99 6.7.2.1p3: a trailing flexible-array
                                 * member is initialized past the struct's fixed
                                 * size - grow the object to cover the FAM data
                                 * run (c-torture execute/20010924-1). */
                                size_t fam_extra = (vdim_count == 0 && vptr_depth == 0) ?
                                    zc_measure_fam_init_bytes(c, &vt) : 0;
                                if (fam_extra > 0) vsize += fam_extra;
                                for (size_t i = 0; i < vsize; i++) zero_cc_emit_u8(&c->out.data_section, 0);
                                uint8_t *vbuf = calloc(vsize > 0 ? vsize : 1, 1);
                                if (vbuf) {
                                    size_t top_cursor = 0;
                                    zero_cc_emit_brace_init_global(c, vreg_type, vbuf, 0, vsize, var_offset, &top_cursor, fam_extra);
                                    memcpy((uint8_t *)c->out.data_section.data + var_offset, vbuf, vsize);
                                } else {
                                    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) c->lex.token_pos++;
                                    if (c->lex.token_pos < c->lex.token_count) c->lex.token_pos++;
                                }
                                free(vbuf);
                            } else if (vptr_depth > 0 && vdim_count == 0 &&
                                       zc_file_address_init(c, var_offset, 8, false)) {
                                /* `&obj`, `&arr[1]` and strings: the shared
                                 * static address evaluator. */
                            } else if (vptr_depth > 0 && vdim_count == 0 &&
                                       (ref_array = zc_global_array_element(c, &ref_end, &ref_addend))) {
                                c->lex.token_pos = ref_end;
                                zero_cc_emit_u64(&c->out.data_section, 0);
                                if (zc_data_reloc_room(c)) {
                                    ZeroCCDataReloc dr = {0};
                                    dr.data_patch_offset = var_offset;
                                    dr.target_kind = 1;
                                    dr.target_data_offset = ref_array->data_offset + ref_addend;
                                    dr.target_global_idx = (int)(ref_array - c->syms.global_vars);
                                    zc_record_static_init_reloc(c, &dr);
                                }
                            } else if (vptr_depth > 0 &&
                                       (c->lex.tokens[c->lex.token_pos].type == TK_AMP ||
                                        c->lex.tokens[c->lex.token_pos].type == TK_LPAREN ||
                                        c->lex.tokens[c->lex.token_pos].type == TK_STRING ||
                                        c->lex.tokens[c->lex.token_pos].type == TK_NUM)) {
                                /* Sprint 65: pointer initializer on a
                                 * struct-definition declarator -
                                 * `struct c { struct b b; } *cptr = (void *)&val;`,
                                 * `static struct Ustr *s1 = ((struct Ustr *) "");`.
                                 * An optional `(type)` cast prefix is skipped, then:
                                 *   &global   -> data reloc (kind 1 / kind 2)
                                 *   "literal" -> reloc into .rodata (kind 0)
                                 *   number    -> constant (0/NULL) */
                                if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                                    size_t q = c->lex.token_pos + 1;
                                    if (q < c->lex.token_count && (c->lex.tokens[q].type == TK_LPAREN || zero_cc_tok_is_type_start(c, q))) {
                                        if (c->lex.tokens[q].type == TK_LPAREN) q++;
                                        int pdepth = 1;
                                        q++;
                                        while (q < c->lex.token_count && pdepth > 0) {
                                            if (c->lex.tokens[q].type == TK_LPAREN) pdepth++;
                                            else if (c->lex.tokens[q].type == TK_RPAREN) pdepth--;
                                            q++;
                                        }
                                        while (q < c->lex.token_count && c->lex.tokens[q].type == TK_STAR) q++;
                                        while (q < c->lex.token_count && c->lex.tokens[q].type == TK_RPAREN) q++;
                                        if (q < c->lex.token_count) c->lex.token_pos = q;
                                    }
                                }
                                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_AMP) {
                                    c->lex.token_pos++;
                                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                                        char ref_name[128];
                                        snprintf(ref_name, sizeof(ref_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                                        c->lex.token_pos++;
                                        ZeroCCGlobalVar *ref_gv = find_global_var(c, ref_name);
                                        int ref_idx = ref_gv ? (int)(ref_gv - c->syms.global_vars) : -1;
                                        zero_cc_emit_u64(&c->out.data_section, 0);
                                        if (zc_data_reloc_room(c)) {
                                            ZeroCCDataReloc dr = {0};
                                            dr.data_patch_offset = var_offset;
                                            if (ref_idx >= 0) {
                                                dr.target_kind = 1;
                                                dr.target_data_offset = ref_gv->data_offset;
                                                dr.target_global_idx = ref_idx;
                                            } else {
                                                dr.target_kind = 2;
                                                dr.target_global_idx = -1;
                                                snprintf(dr.target_extern_name,
                                                         sizeof(dr.target_extern_name), "%s", ref_name);
                                            }
                                            zc_record_static_init_reloc(c, &dr);
                                        }
                                    } else {
                                        while (c->lex.token_pos < c->lex.token_count &&
                                               c->lex.tokens[c->lex.token_pos].type != TK_COMMA &&
                                               c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                                    }
                                } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STRING) {
                                    size_t ro_off = zc_emit_token_string(&c->out.rodata_section, &c->lex.tokens[c->lex.token_pos]);
                                    c->lex.token_pos++;
                                    zero_cc_emit_u64(&c->out.data_section, 0);
                                    if (zc_data_reloc_room(c)) {
                                        ZeroCCDataReloc dr = {0};
                                        dr.data_patch_offset = var_offset;
                                        dr.target_kind = 0; /* .rodata target */
                                        dr.rodata_offset = ro_off;
                                        dr.target_global_idx = -1;
                                        zc_record_static_init_reloc(c, &dr);
                                    }
                                } else {
                                    uint64_t bits = (uint64_t)zero_cc_eval_const_expr(c);
                                    for (size_t b = 0; b < 8; b++) {
                                        zero_cc_emit_u8(&c->out.data_section, (uint8_t)(bits >> (8 * b)));
                                    }
                                }
                            } else {
                                bool vfl = (vt.tag == TYPE_FLOAT || vt.tag == TYPE_DOUBLE);
                                uint64_t bits;
                                if (vfl) { double dv = zero_cc_eval_const_expr_float(c); memcpy(&bits, &dv, sizeof(bits)); }
                                else { int64_t iv = zero_cc_eval_const_expr(c); bits = (uint64_t)iv; }
                                for (size_t b = 0; b < (elem_size > 8 ? 8 : elem_size); b++) {
                                    zero_cc_emit_u8(&c->out.data_section, (uint8_t)(bits >> (8 * b)));
                                }
                                for (size_t i = (elem_size > 8 ? 8 : elem_size); i < vsize; i++) zero_cc_emit_u8(&c->out.data_section, 0);
                            }
                        } else {
                            if (!(vhas_init || vsize < ZERO_CC_BSS_THRESHOLD)) {
                                /* Large zero-init -> .bss (no data-section bytes) */
                                if (vpad > 0 && c->out.data_section.length >= vpad) c->out.data_section.length -= vpad;
                                size_t bss_pad = (elem_align - (c->out.bss_size % elem_align)) % elem_align;
                                c->out.bss_size += bss_pad;
                                var_offset = c->out.bss_size;
                                c->out.bss_size += vsize;
                            } else {
                                for (size_t i = 0; i < vsize; i++) zero_cc_emit_u8(&c->out.data_section, 0);
                            }
                        }
                        if (add_global_var(c, alias, vreg_type, var_offset, vsize, st_is_static || dcl_is_static, vhas_init) < 0) {
                            diag_report_error_at_token(c, "out of memory registering global variable '%s'", alias);
                        }
                        if (c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                            c->lex.token_pos++;
                            bool cstar = (c->lex.token_pos < c->lex.token_count &&
                                          c->lex.tokens[c->lex.token_pos].type == TK_STAR);
                            if (c->lex.token_pos >= c->lex.token_count ||
                                (c->lex.tokens[c->lex.token_pos].type != TK_IDENT && !cstar)) {
                                while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                                break;
                            }
                            int cstar_depth = 0;
                            while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
                                cstar_depth++;
                                c->lex.token_pos++;
                                (void)zc_consume_qualifiers(c, &c->lex.token_pos);
                            }
                            if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_IDENT) {
                                while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                                break;
                            }
                            snprintf(alias, sizeof(alias), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                            c->lex.token_pos++;
                            /* Comma declarator may carry its own pointer/array suffixes */
                            vt = st;
                            for (int cd = 0; cd < cstar_depth; cd++) vt = zero_cc_type_ptr(&vt);
                            /* This declarator's own depth: the pointer
                             * initializer forms below depend on it. */
                            vptr_depth = cstar_depth;
                            varray_len = 1; vdim_count = 0;
                            if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                                while (c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                                    c->lex.token_pos++;
                                    if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                                    else {
                                        int64_t dim = zero_cc_eval_const_expr(c);
                                        if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                                        if (dim < 0) dim = 0;
                                        varray_len *= dim;
                                        if (vdim_count < 8) vdims[vdim_count++] = dim;
                                    }
                                }
                            }
                            continue;
                        }
                        break;
                    } while (1);
                }
            }
            if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
            return;
        } else if (st_name[0] != '\0') {
            /* Opaque / forward struct typedef or declaration: e.g. typedef struct FILE FILE; */
            ZeroCCType *existing = zero_cc_find_struct(c, st_name);
            ZeroCCType st;
            if (existing) {
                st = *existing;
            } else {
                memset(&st, 0, sizeof(st));
                st.tag = is_union ? TYPE_UNION : TYPE_STRUCT;
                st.size = 8;
                st.align = 8;
                snprintf(st.struct_name, sizeof(st.struct_name), "%s", st_name);
                zero_cc_register_struct(c, st_name, st);
            }
            while (c->lex.token_pos < c->lex.token_count &&
                   (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                    c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
                    c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT)) {
                c->lex.token_pos++;
            }
            st.is_atomic |= td_atomic;
            int ptr_depth = 0;
            while (c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
                ptr_depth++;
                c->lex.token_pos++;
                while (c->lex.token_pos < c->lex.token_count &&
                       (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                        c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
                        c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT)) {
                    c->lex.token_pos++;
                }
            }
            /* Function pointer typedef over a tagged struct:
             * `typedef struct JSObjectMap *(*Op)(struct JSObject *);`
             * (c-torture pta-1). The skipped stars belong to the
             * declarator `(*Op)`, so the type is pointer-to-function.
             * `typedef struct Foo *Op;` (plain pointer alias) must not
             * take this branch - it requires the `(*` shape. */
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN &&
                c->lex.token_pos + 1 < c->lex.token_count && c->lex.tokens[c->lex.token_pos + 1].type == TK_STAR) {
                c->lex.token_pos++; /* '(' */
                while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STAR) c->lex.token_pos++;
                char fp_alias[128] = "";
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                    snprintf(fp_alias, sizeof(fp_alias), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                    c->lex.token_pos++;
                }
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
                bool register_alias = is_typedef && fp_alias[0] != '\0';
                /* Stars before `(*Alias)` belong to the return type. */
                ZeroCCType ret_t = st;
                if (register_alias)
                    for (int pd = 0; pd < ptr_depth; pd++) ret_t = zero_cc_type_ptr(&ret_t);
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                    if (register_alias) {
                        ret_t = zc_apply_function_typedef_suffix(c, arena, ret_t);
                    } else {
                        int pdepth = 1;
                        c->lex.token_pos++;
                        while (c->lex.token_pos < c->lex.token_count && pdepth > 0) {
                            ZeroCCTokType tok = c->lex.tokens[c->lex.token_pos++].type;
                            if (tok == TK_LPAREN) pdepth++;
                            else if (tok == TK_RPAREN) pdepth--;
                        }
                    }
                }
                if (register_alias) {
                    ZeroCCType fp_type = zero_cc_type_ptr(&ret_t);
                    fp_type.is_func_ptr = true;
                    zero_cc_register_typedef(c, fp_alias, fp_type);
                }
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                return;
            }
            for (int pd = 0; pd < ptr_depth; pd++) {
                st = zero_cc_type_ptr(&st);
            }
            if (is_typedef) {
                /* Sprint 531: array suffixes and comma declarators
                 * (`typedef struct Pt Pt2[2];` was a parse error). */
                ZeroCCType base_st = st;
                int base_ptr_depth = ptr_depth;
                do {
                    char alias[128] = "";
                    if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                        snprintf(alias, sizeof(alias), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                        c->lex.token_pos++;
                    } else if (ptr_depth == 0) {
                        snprintf(alias, sizeof(alias), "%s", st_name);
                    }
                    int64_t dims[8];
                    int ndims = 0;
                    while (c->lex.token_pos < c->lex.token_count &&
                           c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                        c->lex.token_pos++;
                        int64_t dim = 0;
                        if (c->lex.token_pos < c->lex.token_count &&
                            c->lex.tokens[c->lex.token_pos].type != TK_RBRACKET) {
                            dim = zero_cc_eval_const_expr(c);
                        }
                        if (c->lex.token_pos < c->lex.token_count &&
                            c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET)
                            c->lex.token_pos++;
                        if (ndims < 8) dims[ndims++] = dim;
                    }
                    if (alias[0] != '\0') {
                        ZeroCCType tt = base_st;
                        for (int d = ndims - 1; d >= 0; d--)
                            tt = zero_cc_type_array(&tt, (ssize_t)dims[d]);
                        if (ndims == 0 && ptr_depth == 0 &&
                            (tt.tag == TYPE_STRUCT || tt.tag == TYPE_UNION)) {
                            zero_cc_register_struct(c, alias, tt);
                        }
                        zero_cc_register_typedef(c, alias, tt);
                    }
                    if (c->lex.token_pos >= c->lex.token_count ||
                        c->lex.tokens[c->lex.token_pos].type != TK_COMMA) break;
                    c->lex.token_pos++;
                    ptr_depth = 0;
                    while (c->lex.token_pos < c->lex.token_count &&
                           c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
                        ptr_depth++;
                        c->lex.token_pos++;
                    }
                    st = base_st;
                    /* base_st already carries base_ptr_depth stars;
                     * rebuild from the unstarred struct for comma
                     * declarators with their own star run. */
                    if (base_ptr_depth > 0 && st.base) {
                        ZeroCCType un = *st.base;
                        for (int pd = 1; pd < base_ptr_depth && un.base; pd++)
                            un = *un.base;
                        st = un;
                    }
                    for (int pd = 0; pd < ptr_depth; pd++)
                        st = zero_cc_type_ptr(&st);
                    base_st = st;
                    base_ptr_depth = ptr_depth;
                    if (c->lex.token_pos >= c->lex.token_count ||
                        c->lex.tokens[c->lex.token_pos].type != TK_IDENT) break;
                } while (1);
            }
            if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
            return;
        }
    }
    if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
}

/* Scalar Typedef */
/* Keep the dedicated legacy function-pointer typedef path unchanged. */
static inline bool zc_typedef_group_has_array_suffix(const ZeroCCCompiler *c) {
    size_t p = c->lex.token_pos;
    if (p + 1 >= c->lex.token_count || c->lex.tokens[p].type != TK_LPAREN ||
        (c->lex.tokens[p + 1].type != TK_STAR &&
         c->lex.tokens[p + 1].type != TK_IDENT &&
         c->lex.tokens[p + 1].type != TK_LPAREN)) return false;
    for (int depth = 0; p < c->lex.token_count; p++) {
        ZeroCCTokType t = c->lex.tokens[p].type;
        if (t == TK_LPAREN) depth++;
        else if (t == TK_RPAREN && --depth == 0)
            return p + 1 < c->lex.token_count && c->lex.tokens[p + 1].type == TK_LBRACKET;
        if (t == TK_SEMI || t == TK_EOF) break;
    }
    return false;
}

/* The alias name has already been consumed. Keep the canonical parameter
 * types in the type pool rather than retaining the parser's scratch table. */
static inline ZeroCCType zc_apply_function_typedef_suffix(
    ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCType result)
{
    ZeroCCDeclarator parsed;
    zero_cc_declarator_init(&parsed);
    ZeroCCDeclaratorChunk function = {.kind = ZERO_CC_DECL_CHUNK_FUNCTION};
    function.is_ms_abi = c->pend.ms_abi == 1 || (c->pend.ms_abi == 0 && c->is_win64_abi);
    c->pend.ms_abi = 0;
    function.a32_pcs = c->pend.a32_pcs;
    c->pend.a32_pcs = 0;
    c->lex.token_pos++; /* '(' */
    zero_cc_parse_param_list(c, arena, c->sem_ctx, &function, &parsed, true);
    if (!function.param_list_complete) {
        diag_report_error_at_token(c, "expected ')' closing function typedef parameters");
    } else if (function.param_count && parsed.param_zt && parsed.param_zt_cap >= function.param_count) {
        result.fn_params = zero_cc_type_pool_alloc_fn_params(function.param_count);
        if (result.fn_params) {
            memcpy(result.fn_params, parsed.param_zt, function.param_count * sizeof(*result.fn_params));
            result.fn_param_count = function.param_count;
        }
    }
    /* Trailing pcs attribute: `typedef int fn_t(float) __attribute__((pcs(...)));` */
    if (c->lex.token_pos < c->lex.token_count &&
        c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
        const char *s = c->lex.tokens[c->lex.token_pos].str_val;
        int pcs = strcmp(s, "__zc_pcs_aapcs__") == 0 ? 1
                : strcmp(s, "__zc_pcs_vfp__") == 0 ? 2
                : strcmp(s, "__zc_pcs_bad__") == 0 ? -1 : 0;
        if (pcs) {
            if (pcs < 0) diag_report_warning_at_token(c, "'pcs' attribute ignored");
            else function.a32_pcs = pcs;
            c->lex.token_pos++;
        }
    }
    result.is_func = true;
    result.fn_has_prototype = function.has_prototype;
    result.fn_is_variadic = function.is_variadic;
    result.fn_is_ms_abi = function.is_ms_abi;
    result.fn_a32_pcs = function.a32_pcs;
    zero_cc_declarator_free(&parsed);
    return result;
}

/* `T v;` where `T` is a variably modified array typedef: the bounds come
 * from the type, not the declarator, but the object is still a VLA. */
static inline void zc_adopt_vm_typedef(ZeroCCASTArena *arena, const ZeroCCType *type,
                                bool *has_vla, ASTRef *outer_dim) {
    if (*has_vla || type->tag != TYPE_ARRAY) return;
    const ZeroCCType *level = type;
    while (level->tag == TYPE_ARRAY && level->base && !(level->is_vla && level->vla_dim)) level = level->base;
    if (level->tag != TYPE_ARRAY || !level->is_vla || !level->vla_dim) return;
    *has_vla = true;
    if (type->is_vla) {
        *outer_dim = (ASTRef)type->vla_dim;
    } else {
        *outer_dim = zero_cc_ast_alloc_node(arena, NODE_INT);
        zero_cc_ast_get(arena, *outer_dim)->int_val = (int64_t)type->array_len;
    }
}

/* C99 6.7.8p5: a variably modified typedef's bounds are evaluated once,
 * where the typedef is declared.  Store each in a hidden local and let the
 * type refer to that local; the declaration joins the statement list. */
static inline ASTRef zc_capture_vm_dim(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef dim,
                                       ASTRef *head, ASTRef *tail, ASTRef *tu_use) {
    char name[64];
    snprintf(name, sizeof(name), "__zc_vm_%zu", c->anon_struct_seq++);
    ZeroCCType type = zero_cc_type_int64();
    ZeroCCSym *sym = zero_cc_add_local(c, name, type);
    if (!sym || !c->sem_ctx) return dim;
    ASTRef ref = zero_cc_ast_alloc_node(arena, NODE_DECL);
    ZeroCCASTNode *decl = zero_cc_ast_get(arena, ref);
    decl->s.str = zero_cc_intern_string(c, name);
    decl->s_len = strlen(decl->s.str);
    decl->left = dim;
    decl->aux.step = (uint32_t)(sym - c->loc.syms) + 1;
    decl_node_set_type(c->sem_ctx, decl, zero_cc_type_to_typeinfo(c->sem_ctx->perm_arena, type));
    if (*tail == AST_NULL) *head = ref;
    else zero_cc_ast_get(arena, *tail)->next = ref;
    *tail = ref;
    ASTRef use = zero_cc_ast_alloc_node(arena, NODE_IDENT);
    ZeroCCASTNode *ident = zero_cc_ast_get(arena, use);
    ident->s.str = zero_cc_intern_string(c, name);
    ident->s_len = strlen(ident->s.str);
    /* Sprint 1440: also name the capture local from the TU arena, so a
     * struct member of this typedef can build its TU-arena dimension
     * product (the struct capture clones from the TU arena). */
    *tu_use = AST_NULL;
    if (!c->tu_ast_arena) {
        ZeroCCASTArena *a = (ZeroCCASTArena *)malloc(sizeof(ZeroCCASTArena));
        if (a) {
            zero_cc_ast_arena_init(a, 1024);
            c->tu_ast_arena = a;
        }
    }
    if (c->tu_ast_arena) {
        ZeroCCASTArena *tua = (ZeroCCASTArena *)c->tu_ast_arena;
        *tu_use = zero_cc_ast_alloc_node(tua, NODE_IDENT);
        ZeroCCASTNode *tu_ident = zero_cc_ast_get(tua, *tu_use);
        tu_ident->s.str = zero_cc_intern_string(c, name);
        tu_ident->s_len = strlen(tu_ident->s.str);
    }
    return use;
}

/* True when the rest of a typedef is a list in which some declarator needs
 * the full declarator grammar: parentheses, or at file scope brackets.
 * Block-scope bracket-only lists keep the path that captures VLA bounds. */
static inline bool zc_typedef_list_needs_declarators(const ZeroCCCompiler *c, bool file_scope) {
    int parens = 0, brackets = 0;
    bool comma = false, grouped = false, array = false;
    for (size_t p = c->lex.token_pos; p < c->lex.token_count; p++) {
        const ZeroCCTokType t = c->lex.tokens[p].type;
        if (t == TK_SEMI && !parens && !brackets) break;
        if (t == TK_IDENT && strncmp(c->lex.tokens[p].str_val, "__attribute", 11) == 0) return false;
        if (t == TK_LPAREN) { grouped |= !brackets; parens++; }
        else if (t == TK_RPAREN) parens--;
        else if (t == TK_LBRACKET) { array = true; brackets++; }
        else if (t == TK_RBRACKET) brackets--;
        else if (t == TK_COMMA && !parens && !brackets) comma = true;
    }
    return comma && (grouped || (file_scope && array));
}

/* C99 6.7.5: every declarator of a typedef list applies to the shared
 * specifier type on its own. */
static inline void zc_typedef_declarator_list(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                              ZeroCCType base) {
    for (;;) {
        ZeroCCDeclarator decl;
        bool ok = zero_cc_parse_declarator(c, arena, NULL, &decl, false) && decl.name &&
                  zero_cc_declarator_validate(c, &decl);
        if (ok) zero_cc_register_typedef(c, decl.name, zero_cc_declarator_apply(&decl, base));
        zero_cc_declarator_free(&decl);
        if (!ok || c->lex.token_pos >= c->lex.token_count ||
            c->lex.tokens[c->lex.token_pos].type != TK_COMMA) break;
        c->lex.token_pos++;
    }
    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) {
        c->lex.token_pos++;
    }
    if (c->lex.token_pos < c->lex.token_count) c->lex.token_pos++;
}

static inline ASTRef zero_cc_stmt_typedef_scalar(ZeroCCCompiler *c, ZeroCCASTArena *arena) {
    ASTRef captured = AST_NULL, captured_tail = AST_NULL;
    c->lex.token_pos++; /* consume TK_TYPEDEF */
    size_t td_align = 0;
    (void)zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &td_align);
    (void)td_align;
    ZeroCCTokType t = c->lex.tokens[c->lex.token_pos].type;
    ZeroCCType ttype; memset(&ttype, 0, sizeof(ttype));
    bool is_unsigned = false;
    bool is_signed = false;
    bool is_atomic = false;

    /* Handle _Atomic qualifier at the start: typedef _Atomic int x; */
    if (t == TK_ATOMIC) {
        is_atomic = true;
        c->lex.token_pos++;
        t = c->lex.tokens[c->lex.token_pos].type;
    }

    /* Type qualifiers on the typedef base (C99 6.7.5 flexible order): a
     * leading `const`/`volatile` (`typedef const int Q;`, c-torture
     * pr22013-1) was not handled, so the typedef alias was never
     * registered and every later use of the name was an undeclared
     * identifier. Record the leading qualifiers and re-read the base
     * token; trailing qualifiers are handled after the base type. */
    bool td_const = false, td_volatile = false;
    bool is_long_long = false;
    bool is_long_double = false;
    while (t == TK_CONST || t == TK_VOLATILE) {
        if (t == TK_CONST) td_const = true;
        if (t == TK_VOLATILE) td_volatile = true;
        c->lex.token_pos++;
        t = c->lex.tokens[c->lex.token_pos].type;
    }

    /* GNU vector attribute leading the typedef base:
     * `typedef __attribute__((__vector_size__(16))) short V;`
     * Same for mode(X): `typedef __attribute__((mode(QI))) unsigned int V;` */
    size_t vec_attr_size = 0;
    size_t align_attr_val = 0;
    size_t lead_mode_bytes = 0;
    {
        size_t save = c->lex.token_pos;
        size_t probe = 0;
        bool consumed = false;
        /* Markers may chain in any order: consume them all, then require a
         * base-type keyword (rewind otherwise). */
        for (int mk = 0; mk < 4; mk++) {
            bool got = false;
            if (vec_attr_size == 0 &&
                zero_cc_parse_vector_attr(c, &c->lex.token_pos, &probe)) {
                vec_attr_size = probe;
                got = true;
            }
            if (align_attr_val == 0 &&
                zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) {
                align_attr_val = probe;
                got = true;
            }
            if (zero_cc_parse_mode_attr(c, &c->lex.token_pos, &probe)) {
                lead_mode_bytes = probe;
                got = true;
            }
            if (!got) break;
            consumed = true;
        }
        if (consumed) {
            ZeroCCTokType nt = c->lex.token_pos < c->lex.token_count ? c->lex.tokens[c->lex.token_pos].type : TK_EOF;
            if (nt == TK_INT || nt == TK_CHAR || nt == TK_SHORT || nt == TK_LONG ||
                nt == TK_SIGNED || nt == TK_UNSIGNED || nt == TK_FLOAT_KW ||
                nt == TK_DOUBLE_KW || nt == TK_BOOL_KW || nt == TK_VOID) {
                t = nt;
            } else {
                c->lex.token_pos = save;
                vec_attr_size = 0;
                align_attr_val = 0;
                lead_mode_bytes = 0;
            }
        }
    }

    if (t == TK_UNSIGNED) { is_unsigned = true; c->lex.token_pos++; t = c->lex.tokens[c->lex.token_pos].type; }
    else if (t == TK_SIGNED) { is_signed = true; c->lex.token_pos++; t = c->lex.tokens[c->lex.token_pos].type; }

    if (t == TK_TYPEOF || t == TK_TYPEOF_UNQUAL) {
        ttype = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
    }
    else if (t == TK_IDENT && zero_cc_tok_is_complex_spec(c->lex.tokens[c->lex.token_pos].str_val)) {
        /* C99 6.7.2.3 prefix complex: `typedef _Complex double C;` */
        c->lex.token_pos++;
        /* `typedef _Complex C;` is `_Complex double` (GNU). */
        ZeroCCType inner = zero_cc_tok_is_type_start(c, c->lex.token_pos)
            ? zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos) : zero_cc_type_double();
        zc_reject_complex_decimal(c, &inner);
        ttype = zc_type_complex_leaf(inner, false, false);
    }
    else if (t == TK_INT) { c->lex.token_pos++; ttype = zero_cc_type_int(); }  /* signedness applied below */
    else if (t == TK_CHAR) { c->lex.token_pos++; ttype = zero_cc_type_plain_char(c); }
    else if (t == TK_VOID) { ttype = zero_cc_type_void(); c->lex.token_pos++; }
    else if (t == TK_FLOAT_KW) { ttype = zero_cc_type_float(); c->lex.token_pos++; }
    else if (t == TK_DOUBLE_KW) {
        ttype = zero_cc_type_double(); c->lex.token_pos++;
        /* Sprint 531: `typedef double long DL;` specifier order. */
        if (c->lex.token_pos < c->lex.token_count &&
            c->lex.tokens[c->lex.token_pos].type == TK_LONG) {
            c->lex.token_pos++;
            is_long_double = true;
        }
    }
    else if (t == TK_BOOL_KW) { ttype = zero_cc_type_bool(); c->lex.token_pos++; }
    else if (t == TK_SHORT) {
        c->lex.token_pos++;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_INT) c->lex.token_pos++;
    }
    else if (t == TK_LONG) {
        c->lex.token_pos++;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LONG) {
            c->lex.token_pos++;
            is_long_long = true;
        }
        /* Sprint 531: `typedef long double LDT;` - the `double` was
         * never consumed, so the alias registered as int64 and the
         * leftover declarator re-parsed as a variable. */
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_DOUBLE_KW) {
            c->lex.token_pos++;
            is_long_double = true;
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_INT) c->lex.token_pos++;
    }
    else if (t == TK_IDENT) {
        const char *tname = c->lex.tokens[c->lex.token_pos].str_val;
        if (tname && strcmp(tname, "__builtin_va_list") == 0) {
            ttype = zc_builtin_va_list_type(c);
            c->lex.token_pos++;
        } else if (tname && strcmp(tname, "__builtin_ms_va_list") == 0) {
            ZeroCCType ch = zero_cc_type_char();
            ttype = zero_cc_type_ptr(&ch);
            c->lex.token_pos++;
        } else if (tname &&
                   (strcmp(tname, "__int128") == 0 || strcmp(tname, "__int128_t") == 0 ||
                    strcmp(tname, "__uint128_t") == 0)) {
            /* GNU 128-bit base type. `__uint128_t` is always unsigned;
             * `__int128`/`__int128_t` follow the `unsigned`/`signed` specifier. */
            bool u = (strcmp(tname, "__uint128_t") == 0) || is_unsigned;
            ttype = u ? zero_cc_type_uint128() : zero_cc_type_int128();
            c->lex.token_pos++;
        } else if (tname && strcmp(tname, "__float128") == 0) {
            /* GNU __float128 (Sprint 112): 16-byte object, double value model. */
            ttype = zero_cc_type_float128();
            c->lex.token_pos++;
        } else if (tname && strcmp(tname, "_Float16") == 0) {
            ttype = zero_cc_type_half();
            c->lex.token_pos++;
        } else if (tname && strcmp(tname, "__bf16") == 0) {
            ttype = zero_cc_type_bf16();
            c->lex.token_pos++;
        } else if (tname && (strcmp(tname, "_Float32") == 0)) {
            /* C23 _FloatN (Sprint 160) - nearest supported width (see
             * zc_parse_basic_type_spec for the full mapping). */
            ttype = zero_cc_type_float32();
            c->lex.token_pos++;
        } else if (tname && (strcmp(tname, "_Float64") == 0 ||
                             strcmp(tname, "_Float32x") == 0)) {
            ttype = zero_cc_type_double();
            c->lex.token_pos++;
        } else if (tname && (strcmp(tname, "_Float128") == 0 ||
                             strcmp(tname, "_Float64x") == 0)) {
            ttype = zero_cc_type_float128();
            c->lex.token_pos++;
        } else if (tname && strcmp(tname, "_Decimal32") == 0) {
            ttype = zero_cc_type_decimal32();
            c->lex.token_pos++;
        } else if (tname && strcmp(tname, "_Decimal64") == 0) {
            ttype = zero_cc_type_decimal64();
            c->lex.token_pos++;
        } else if (tname && strcmp(tname, "_Decimal128") == 0) {
            ttype = zero_cc_type_decimal128();
            c->lex.token_pos++;
        } else {
            ZeroCCType *found = zero_cc_find_typedef(c, tname);
            if (found) {
                ttype = *found;
                c->lex.token_pos++;
            } else if (!is_unsigned && !is_signed) {
                ttype = zero_cc_type_int();
                /* C89 implicit-int typedef: `typedef a;` / `typedef f, g;`
                 * - the identifier is the ALIAS of an int typedef, not a
                 * type name (the declaration ends right after it).  Leave
                 * the token unconsumed so the alias reader below picks it
                 * up; otherwise consume it as a defaulted type name. */
                if (!(c->lex.token_pos + 1 < c->lex.token_count &&
                      (c->lex.tokens[c->lex.token_pos + 1].type == TK_SEMI ||
                       c->lex.tokens[c->lex.token_pos + 1].type == TK_COMMA))) {
                    c->lex.token_pos++;
                }
            } else {
                ttype = is_unsigned ? zero_cc_type_uint32() : zero_cc_type_int();
            }
        }
    } else {
        ttype = is_unsigned ? zero_cc_type_uint32() : zero_cc_type_int();
    }
    /* C99 6.7.2.1: the order of type specifiers in a specifier sequence is
     * free - `short unsigned int`, `long unsigned int`, `int unsigned`,
     * `char signed` are all legal, but the leading signedness above caught
     * only `unsigned <base>`.  Consume a trailing signedness here and apply
     * it when finalizing the keyword base types.  Without this the typedef
     * was silently dropped and the leftover `unsigned int W;` re-parsed as
     * a global variable (c-torture compile/regs-arg-size: the file's own
     * `typedef long unsigned int size_t;` vanished). */
    if ((t == TK_INT || t == TK_CHAR || t == TK_SHORT || t == TK_LONG) &&
        c->lex.token_pos < c->lex.token_count &&
        (c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED ||
         c->lex.tokens[c->lex.token_pos].type == TK_SIGNED)) {
        if (c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED) is_unsigned = true;
        else is_signed = true;
        c->lex.token_pos++;
        /* `short unsigned int` / `long unsigned int`: the `int` follows
         * the trailing signedness, not the base keyword. */
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_INT) {
            c->lex.token_pos++;
        }
    }
    if (t == TK_SHORT) {
        ttype = is_unsigned ? zero_cc_type_uint16() : zero_cc_type_int16();
    } else if (is_long_double) {
        ttype = zc_long_double_is_double(c) ? zero_cc_type_double()
                                            : zero_cc_type_long_double();
    } else if (t == TK_LONG) {
        if (is_long_long || !zc_long_is_32(c)) {
            ttype = is_unsigned ? zero_cc_type_uint64() : zero_cc_type_int64();
        } else {
            ttype = is_unsigned ? zero_cc_type_uint32() : zero_cc_type_int();
        }
        ttype.long_rank = zc_long_is_32(c) ? !is_long_long : is_long_long;
    } else if (is_unsigned) {
        ttype.is_plain_char = false;
        if (ttype.tag == TYPE_INT8) ttype.tag = TYPE_UINT8;
        else if (ttype.tag == TYPE_INT16) ttype.tag = TYPE_UINT16;
        else if (ttype.tag == TYPE_INT32) ttype.tag = TYPE_UINT32;
        else if (ttype.tag == TYPE_INT64) ttype.tag = TYPE_UINT64;
    }
    if (is_signed && t == TK_CHAR) {
        /* Explicit `signed char` is not plain char on unsigned-char ABIs. */
        ttype.tag = TYPE_INT8;
        ttype.is_plain_char = false;
    }
    if (is_atomic) ttype.is_atomic = true;
    if (lead_mode_bytes > 0) {
        ttype = zero_cc_type_apply_mode(ttype, lead_mode_bytes);
    }
    /* GNU vector attribute trailing the base: `typedef signed char V
     * __attribute__((__vector_size__(16)));` - wraps the element type in a
     * vector ZeroCCType (TYPE_USER_0) with the given total width. */
    for (int mk = 0; mk < 4; mk++) {
        size_t probe = 0;
        bool got = false;
        if (vec_attr_size == 0 && zero_cc_parse_vector_attr(c, &c->lex.token_pos, &probe)) {
            vec_attr_size = probe;
            got = true;
        }
        if (align_attr_val == 0 && zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) {
            align_attr_val = probe;
            got = true;
        }
        /* GNU mode(X) trailing the base: `typedef unsigned int
         * __attribute__((mode(QI))) u8;` (c-torture execute/memclr) -
         * resize the integer base before the alias name is read. The loop
         * also handles chained attributes in any order (pr23135: mode +
         * vector_size). */
        if (zero_cc_parse_mode_attr(c, &c->lex.token_pos, &probe)) {
            ttype = zero_cc_type_apply_mode(ttype, probe);
            got = true;
        }
        if (!got) break;
    }
    if (vec_attr_size > 0 && !zero_cc_type_is_vector(&ttype)) {
        ttype = zero_cc_type_vector(&ttype, vec_attr_size);
    }
    /* C99 6.7.2.3 suffix complex: `typedef double _Complex C;` */
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
        zero_cc_tok_is_complex_spec(c->lex.tokens[c->lex.token_pos].str_val) &&
        !ttype.is_complex) {
        c->lex.token_pos++;
        zc_reject_complex_decimal(c, &ttype);
        ttype = zero_cc_type_complex(&ttype);
    }
    if (align_attr_val > 0 && align_attr_val > ttype.align) {
        ttype.align = align_attr_val;
        if (ttype.size < align_attr_val) ttype.size = align_attr_val;
        if ((ttype.size % align_attr_val) != 0) {
            ttype.size = (ttype.size + align_attr_val - 1) / align_attr_val * align_attr_val;
        }
    }
    ZeroCCType base_ttype = ttype; /* pre-pointer-wrap, per comma declarator */
    /* Trailing type qualifiers before the pointer run (C99 6.7.5):
     * `typedef int const Q;` / `typedef char volatile V;`. */
    if (td_const) ttype.is_const = true;
    if (td_volatile) ttype.is_volatile = true;
    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
            c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE)) {
        if (c->lex.tokens[c->lex.token_pos].type == TK_CONST) ttype.is_const = true;
        if (c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) ttype.is_volatile = true;
        c->lex.token_pos++;
    }
    if (vec_attr_size == 0 && zc_typedef_list_needs_declarators(c, arena == c->tu_ast_arena)) {
        zc_typedef_declarator_list(c, arena, ttype);
        return AST_NULL;
    }
    while (c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
        c->lex.token_pos++;
        ttype = zero_cc_type_ptr(&ttype);
        while (c->lex.token_pos < c->lex.token_count &&
               (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
                c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT)) {
            if (c->lex.tokens[c->lex.token_pos].type == TK_CONST) ttype.is_const = true;
            if (c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) ttype.is_volatile = true;
            c->lex.token_pos++;
        }
    }

    if (arena == c->tu_ast_arena && zc_typedef_group_has_array_suffix(c)) {
        ZeroCCDeclarator decl;
        if (zero_cc_parse_declarator(c, arena, NULL, &decl, false) && decl.name &&
            zero_cc_declarator_validate(c, &decl)) {
            ZeroCCType result = zero_cc_declarator_apply(&decl, ttype);
            zero_cc_register_typedef(c, decl.name, result);
        }
        zero_cc_declarator_free(&decl);
        if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
        return AST_NULL;
    }

    size_t grouped = c->lex.token_pos;
    if (arena == c->tu_ast_arena && grouped + 3 < c->lex.token_count &&
        c->lex.tokens[grouped].type == TK_LPAREN && c->lex.tokens[grouped + 1].type == TK_IDENT &&
        c->lex.tokens[grouped + 2].type == TK_RPAREN && c->lex.tokens[grouped + 3].type == TK_LPAREN) {
        const char *alias = c->lex.tokens[grouped + 1].str_val;
        c->lex.token_pos = grouped + 3;
        ttype = zc_apply_function_typedef_suffix(c, arena, ttype);
        zero_cc_register_typedef(c, alias, ttype);
        if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
        return AST_NULL;
    }

    /* Function pointer typedef: typedef RetType (*Alias)(params...);
     * C99 6.7.5.3 spiral rule: the stars BEFORE `(` belong to the RETURN
     * type - `T * (*f)(args)` is a pointer to a function returning T*.
     * The funcptr's pointee must therefore be the fully-starred return
     * type, not the bare base (c-torture pta-1: `JSObject *(*Op)(...)`
     * calls came back as by-value structs and REJECTed on assignment). */
    if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
        c->lex.token_pos++; /* consume '(' */
        while (c->lex.tokens[c->lex.token_pos].type == TK_STAR) c->lex.token_pos++;
        char alias[128] = "";
        if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
            snprintf(alias, sizeof(alias), "%s", c->lex.tokens[c->lex.token_pos].str_val);
            c->lex.token_pos++;
        }
        if (c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
        if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
            /* Keep the fixed/variadic distinction and parameter types for
             * indirect calls, just as for a spelled-out declarator. */
            ttype = zc_apply_function_typedef_suffix(c, arena, ttype);
        }
        ZeroCCType fp_type = zero_cc_type_ptr(&ttype);
        fp_type.is_func_ptr = true;
        if (alias[0] != '\0') {
            zero_cc_register_typedef(c, alias, fp_type);
        }
        if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
        return AST_NULL;
    }

    if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
        /* C99 6.7.8: comma-separated declarators
         * (`typedef unsigned char UCHAR, *PUCHAR;`) - each gets its own
         * pointer chain (c-torture pr44831). */
        do {
            char alias[128];
            memset(alias, 0, sizeof(alias));
            snprintf(alias, sizeof(alias), "%s", c->lex.tokens[c->lex.token_pos].str_val);
            c->lex.token_pos++;
            /* GNU vector attribute trailing the typedef name (a declarator
             * attribute): `typedef signed char V __attribute__((__vector_size__(16)));`
             * Must be consumed before the function-typedef check below so the
             * marker's `(` is not read as a parameter list. Same for mode(X)
             * in position 2 (`typedef unsigned u32 __attribute__((mode(SI)));` -
             * c-torture cbrt): the marker is skipped, the width stays.
             * (Position-1 mode, i.e. before the base type, is applied above.) */
            {
                size_t probe = 0;
                if (vec_attr_size == 0 && zero_cc_parse_vector_attr(c, &c->lex.token_pos, &probe)) {
                    vec_attr_size = probe;
                }
                size_t mbytes = 0;
                if (zero_cc_parse_mode_attr(c, &c->lex.token_pos, &mbytes) && mbytes)
                    ttype = zero_cc_type_apply_mode(ttype, mbytes);
            }
            /* C99 6.7.8: array typedef `typedef T name[N];` / `typedef char A28[28];`
             * Non-constant dimensions are VLA typedefs (C99 6.7.8p5):
             * the alias carries the dimension expression and `sizeof name`
             * is evaluated at runtime (c-torture pr54552-1, 20040411-1). */
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                int64_t t_dims[8];
                bool t_vla[8];
                size_t t_vla_expr[8]; /* ASTRef of the runtime dimension */
                size_t t_vla_expr_tu[8]; /* TU-arena form (Sprint 1440) */
                int t_dim_count = 0;
                while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                    c->lex.token_pos++;
                    int64_t td = 0;
                    bool td_vla = false;
                    size_t td_expr = 0;
                    size_t td_expr_tu = 0;
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACKET) {
                        if (zc_typedef_dim_is_const(c, c->lex.token_pos)) {
                            td = zero_cc_eval_const_expr(c);
                        } else {
                            td_expr = parse_expr_ast_internal(c, arena);
                            if (arena != c->tu_ast_arena) {
                                ASTRef tu_use = AST_NULL;
                                td_expr = zc_capture_vm_dim(c, arena, (ASTRef)td_expr,
                                                            &captured, &captured_tail,
                                                            &tu_use);
                                td_expr_tu = tu_use;
                            } else {
                                td_expr_tu = td_expr;
                            }
                            td_vla = true;
                        }
                    }
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) {
                        c->lex.token_pos++;
                    } else {
                        /* Malformed dimension: skip to ']' or ';' to recover. */
                        while (c->lex.token_pos < c->lex.token_count &&
                               c->lex.tokens[c->lex.token_pos].type != TK_RBRACKET &&
                               c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                        if (c->lex.token_pos < c->lex.token_count &&
                            c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                        break;
                    }
                    if (td < 0) td = 0;
                    if (t_dim_count < 8) {
                        t_dims[t_dim_count] = td;
                        t_vla[t_dim_count] = td_vla;
                        t_vla_expr[t_dim_count] = td_expr;
                        t_vla_expr_tu[t_dim_count] = td_expr_tu;
                        t_dim_count++;
                    }
                }
                /* Each level is built as the declarator path builds it, so
                 * `sizeof` and object declarations see every runtime bound.
                 * A VLA level's `size` is its element's static factor. */
                ZeroCCType tt2 = ttype;
                for (int d = t_dim_count - 1; d >= 0; d--) {
                    if (t_vla[d]) {
                        ZeroCCType elem = tt2;
                        tt2 = zero_cc_type_array(&elem, 0);
                        tt2.is_vla = true;
                        tt2.vla_dim = t_vla_expr[d];
                        tt2.vla_dim_tu = t_vla_expr_tu[d];
                        tt2.size = elem.size > 0 ? elem.size : 1;
                        tt2.align = elem.align > 0 ? elem.align : 1;
                    } else {
                        tt2 = zero_cc_type_array(&tt2, (ssize_t)t_dims[d]);
                    }
                }
                ttype = tt2;
            }
            /* File-scope function typedefs retain their full signature.
             * Keep the legacy block-scope typedef path unchanged. */
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN &&
                arena == c->tu_ast_arena) {
                ttype = zc_apply_function_typedef_suffix(c, arena, ttype);
            } else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                int pdepth = 1;
                c->lex.token_pos++;
                while (c->lex.token_pos < c->lex.token_count && pdepth > 0) {
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) pdepth++;
                    else if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) pdepth--;
                    c->lex.token_pos++;
                }
                ttype.is_func = true;
            }
            if (vec_attr_size > 0 && !zero_cc_type_is_vector(&ttype)) {
                ttype = zero_cc_type_vector(&ttype, vec_attr_size);
            }
            zero_cc_register_typedef(c, alias, ttype);
            if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_COMMA) break;
            c->lex.token_pos++; /* ',' */
            ttype = base_ttype; /* next declarator: re-wrap its own stars */
            while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
                ttype = zero_cc_type_ptr(&ttype);
                c->lex.token_pos++;
            }
            if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_IDENT) {
                while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                return AST_NULL;
            }
        } while (1);
    }
    if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
    return captured;
}

#endif /* ZERO_CC_STATEMENTS_DEFINITIONS_H */
