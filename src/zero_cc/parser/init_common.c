/* Shared aggregate-initializer designator engine (Sprint 114 Tier C: converted from init_common.h; the
 * header keeps the prototypes). */

#include "zero_cc/parser/parser.h"
#include "zero_cc/parser/const_eval.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/types/emit_helpers.h"

#include "zero_cc/parser/init_common.h"
#include "zero_cc/parser/init_addr_prefix.h"
#include "zero_cc/parser/quad_fold.h"
#include "zero_cc/parser/fp_const_value.h"
#include "zero_cc/parser/dec_fold.h"

/*
 * ZeroCC - Shared C99 6.7.8/6.7.9 aggregate-initializer designator engine
 * (Sprint 44)
 *
 * Both aggregate-initializer walkers must agree on designator semantics:
 *   - the AST parser (src/zero_cc/parser/ast_expr.h) stamps elements with
 *     their absolute placement in the outermost aggregate (ZC_INIT_ABS_TAG
 *     in desig_idx) for the lowering pass, and
 *   - the global/static walker (src/zero_cc/jit/compile_unit.h) writes
 *     constant values directly into the .data/.rodata buffer.
 *
 * This header centralizes the type-level resolution so both paths place
 * nested sub-aggregate designators (`.m = { .f = v }`, `.m[i]`, `[i..j]`
 * ranges, designator chains `.a.b = v`) at the same offsets.
 */

/* Initializer recognizers stage a complete edge before committing it.
 * Layout, IPO and mirror users observe only committed records. */
void zc_record_static_init_reloc(ZeroCCCompiler *c, const ZeroCCDataReloc *edge) {
    if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS)
        c->out.data_relocs[c->out.data_reloc_count++] = *edge;
}

/* Probe if c->lex.token_pos starts a compound-literal pointer initializer:
 *   [ (cast) ]* & [ ( ) ]* (Type) { ... } [ .member | [idx] ]*
 * Returns true if matched. */
bool zc_probe_clit_init(ZeroCCCompiler *c, size_t pos,
                                      size_t *out_clit_type_pos,
                                      size_t *out_brace_pos) {
    size_t p = pos;
    while (p < c->lex.token_count) {
        if (c->lex.tokens[p].type == TK_AMP) {
            p++;
            continue;
        }
        if (c->lex.tokens[p].type == TK_LPAREN) {
            if (p + 1 < c->lex.token_count && zero_cc_tok_is_type_start(c, p + 1)) {
                size_t q = p + 1;
                size_t type_start = q;
                (void)zero_cc_parse_type_name_at_pos(c, &q);
                while (q < c->lex.token_count && c->lex.tokens[q].type == TK_STAR) q++;
                if (q < c->lex.token_count && c->lex.tokens[q].type == TK_RPAREN) {
                    if (q + 1 < c->lex.token_count && c->lex.tokens[q + 1].type == TK_LBRACE) {
                        /* Found (Type) { */
                        if (out_clit_type_pos) *out_clit_type_pos = type_start;
                        if (out_brace_pos) *out_brace_pos = q + 1;
                        return true;
                    }
                    /* It was a cast: (type) ... */
                    p = q + 1;
                    continue;
                }
            }
            /* Plain '(' wrapper */
            p++;
            continue;
        }
        break;
    }
    return false;
}

/* Materialize a member's value-target type (for recursion into
 * sub-aggregates).  A struct/union member keeps its full type in m->base;
 * an array member's element type in m->base with array_len derived from
 * the stored size. */
/* Sprint 753: a complex member spelled through a typedef
 * (`typedef _Complex _Float16 chalf; struct { chalf z; }`) records
 * is_complex on m->base (the typedef type), not on the member;
 * brace init must still see two half leaves. The element type is
 * m->base->base then, else the member tag with its half/bf16 flags
 * (keyword `_Complex _Float16` member: tag UINT16, is_half set). */
static bool zc_init_member_is_complex(const ZeroCCStructMember *m) {
    return m->is_complex ||
           (m->base && m->base->is_complex && m->tag != TYPE_ARRAY &&
            m->tag != TYPE_PTR);
}
static ZeroCCType zc_init_member_cx_elem(const ZeroCCStructMember *m) {
    ZeroCCType el;
    memset(&el, 0, sizeof(el));
    if (m->base && m->base->is_complex && m->base->base) {
        el = *m->base->base;
    } else {
        el.tag = m->tag;
        el.is_half = m->is_half;
        el.is_bf16 = m->is_bf16;
    }
    el.size = m->size / 2;
    el.align = m->align;
    return el;
}

ZeroCCType zc_init_member_value_type(const ZeroCCStructMember *m) {
    ZeroCCType t;
    memset(&t, 0, sizeof(t));
    if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base) {
        t = *m->base;
    } else if (m->tag == TYPE_ARRAY && m->base) {
        t.tag = TYPE_ARRAY;
        t.base = m->base;
        t.array_len = (m->base->size > 0 && m->size >= m->base->size) ? m->size / m->base->size : 0;
        t.size = m->size;
        t.align = m->align;
    } else {
        t.tag = m->tag;
        t.size = m->size;
        t.align = m->align;
        t.base = m->base;
        t.is_float128 = m->is_float128;
        t.is_long_double = m->is_long_double;
        zero_cc_type_set_decimal_width(&t, m->dec_width);
        t.is_plain_char = m->is_plain_char;
    }
    return t;
}

bool zc_init_member_leaf_count(const ZeroCCStructMember *m, size_t *out) {
    if (m->base && m->base->tag == TYPE_USER_0 &&
        zero_cc_type_is_vector(m->base)) {
        /* Sprint 537: a GNU vector member (stamped TYPE_STRUCT with
         * the full vector type in base) initializes lane by lane,
         * like an array member - counting it as one scalar leaf made
         * {{1,2,3,4},5} store lane 0 only and put 2 in the next
         * member. */
        *out = m->base->array_len ? m->base->array_len : 1;
        return true;
    }
    if (zc_init_member_is_complex(m)) {
        /* C99 6.7.9: a complex member initializes from two scalar leaves
         * ({ re, im }); a single scalar sets (value, 0). */
        *out = 2;
        return true;
    }
    if (m->tag == TYPE_ARRAY && m->base && m->base->size > 0) {
        size_t count = m->size / m->base->size;
        *out = count * zc_object_count_scalar_leaves(m->base);
        if (*out == 0) *out = m->is_flexible ? 1 : count;
        return true;
    }
    if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) && m->base && m->base->member_count > 0) {
        *out = zc_object_count_scalar_leaves(m->base);
        if (*out == 0) *out = 1;
        return true;
    }
    *out = 1;
    return true;
}

/* Placement target of one initializer value at a brace-init level. */

/* Leaf index of member mi within struct/union type st (sum of the leaf
 * counts of the preceding members). */
size_t zc_init_member_leaf_start(const ZeroCCType *st, size_t mi) {
    size_t acc = 0;
    if (!st->members) return 0;
    for (size_t i = 0; i < mi && i < st->member_count; i++) {
        size_t lc;
        zc_init_member_leaf_count(&st->members[i], &lc);
        acc += lc;
    }
    return acc;
}

/* Positional (no designator) element at *cursor of type t: resolve the
 * value target.  For a struct/union member or an array element that is an
 * aggregate, the target is that sub-object (a nested brace list belongs
 * there); scalar leaves are direct value targets. */
bool zc_init_resolve_positional(const ZeroCCType *t, size_t *cursor, size_t base_off,
                                              size_t fam_bytes, ZcInitTarget *out,
                                              const ZeroCCToken *tok, size_t tok_pos,
                                              size_t tok_count) {
    out->union_count = 0;
    zc_init_collect_positional_crossings(t, *cursor, base_off, out);
    bool utf16_string = tok && tok_pos < tok_count && tok[tok_pos].type == TK_STRING && tok[tok_pos].is_utf16;
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        if (!t->members) return false;
        size_t member_start = 0;
        for (size_t mi = 0; mi < t->member_count; mi++) {
            const ZeroCCStructMember *m = &t->members[mi];
            size_t leaves_m = 1;
            if (m->is_flexible) {
                /* C99 6.7.2.1p3: a trailing flexible array member receives
                 * the remaining initializer elements, placed after the
                 * struct's fixed portion (it adds nothing to sizeof).
                 * Reachable only once every fixed member is filled. */
                if (*cursor >= member_start && m->tag == TYPE_ARRAY &&
                    m->base && m->base->size > 0) {
                    const ZeroCCType *el = m->base;
                    size_t local = *cursor - member_start;
                    out->in_member = true;
                    out->abs_off = base_off + t->size + local * el->size;
                    out->val_type.tag = el->tag;
                    out->val_type.size = el->size;
                    out->val_type.align = el->align;
                    out->val_type.base = el->base;
                        out->val_type.is_half = el->is_half;
                        out->val_type.is_bf16 = el->is_bf16;
                        out->val_type.is_float128 = el->is_float128;
                        out->val_type.is_long_double = el->is_long_double;
                        zero_cc_type_set_decimal_width(&out->val_type, el->dec_width);
                    out->is_scalar = true;
                    out->scalar_sz = (el->size > 8) ? 8 : (el->size ? el->size : 4);
                    out->advance = 1;
                    if (el->tag == TYPE_INT8 || el->tag == TYPE_UINT8) {
                        /* String-fill context: the caller sized the object
                         * for the whole FAM data run, so report it in full. */
                        out->arr_ctx_off = base_off + t->size;
                        out->arr_ctx_size = fam_bytes;
                    }
                    return true;
                }
                continue;
            }
            zc_init_member_leaf_count(m, &leaves_m);
            /* Anonymous struct/union group (flattened into this type): a braced
             * initializer at its first member initializes the outermost
             * unentered group. */
            uint8_t entered = (mi == 0) ? t->anon_entered : 0;
            uint8_t avail = (m->anon_depth > entered) ? (uint8_t)(m->anon_depth - entered) : 0;
            if (avail > 0 && *cursor == member_start &&
                tok && tok_pos < tok_count && tok[tok_pos].type == TK_LBRACE) {
                uint8_t g = (uint8_t)(avail - 1);
                uint16_t glen = m->anon_lens[g];
                bool gunion = ((m->anon_union_mask >> g) & 1u) != 0;
                if (glen > 0 && mi + glen <= t->member_count) {
                    size_t group_leaves = 0;
                    for (size_t gi = 0; gi < glen; gi++) {
                        size_t lc;
                        zc_init_member_leaf_count(&t->members[mi + gi], &lc);
                        group_leaves += lc;
                    }
                    ZeroCCType gv = *t;
                    gv.tag = gunion ? TYPE_UNION : TYPE_STRUCT;
                    gv.members = t->members + mi;
                    gv.member_count = glen;
                    gv.members_cap = 0;
                    gv.anon_entered = (uint8_t)(entered + 1);
                    out->in_member = true;
                    out->abs_off = base_off;
                    out->val_type = gv;
                    out->is_scalar = false;
                    out->scalar_sz = 0;
                    out->local_leaf = 0;
                    out->advance = group_leaves;
                    return true;
                }
            }
            if (*cursor < member_start + leaves_m) {
                size_t local = *cursor - member_start;
                out->in_member = true;
                if (m->tag == TYPE_ARRAY && m->base && m->base->size > 0) {
                    const ZeroCCType *el = m->base;
                    size_t per = zc_object_count_scalar_leaves(el);
                    /* A designator nested inside the member's brace group
                     * (`{{ [0 ... 87] = 0xaa }}`) requires the WHOLE member
                     * as the value target so the range broadcasts per element
                     * (c-torture execute/memclr). Every other shape keeps the
                     * historic element-`local` scalar target (pr87053). */
                    bool nested_desig = (per <= 1 && tok);
                    if (nested_desig) {
                        size_t p = tok_pos;
                        while (p < tok_count && tok[p].type == TK_LBRACE) p++;
                        nested_desig = (p < tok_count && tok[p].type == TK_LBRACKET);
                    }
                    /* A brace group initializes the WHOLE member even when its
                     * element is scalar (C99 6.7.9p17). */
                    bool braced = (tok && tok_pos < tok_count && tok[tok_pos].type == TK_LBRACE);
                    if (per <= 1 && !nested_desig && !braced) {
                        out->abs_off = base_off + m->offset + local * el->size;
                        out->val_type.tag = el->tag;
                        out->val_type.size = el->size;
                        out->val_type.align = el->align;
                        out->val_type.base = el->base;
                        out->val_type.is_half = el->is_half;
                        out->val_type.is_bf16 = el->is_bf16;
                        out->val_type.is_float128 = el->is_float128;
                        out->val_type.is_long_double = el->is_long_double;
                        zero_cc_type_set_decimal_width(&out->val_type, el->dec_width);
                        out->is_scalar = true;
                        out->scalar_sz = (el->size > 8) ? 8 : (el->size ? el->size : 4);
                        out->advance = 1;
                        if (zc_matches_string_units(el->tag, utf16_string ? 2 : 1)) {
                            out->arr_ctx_off = base_off + m->offset;
                            out->arr_ctx_size = m->size;
                        } else if (el->tag == TYPE_ARRAY && el->base &&
                                   (zc_matches_string_units(el->base->tag, utf16_string ? 2 : 1))) {
                            out->arr_ctx_off = base_off + m->offset + local * el->size;
                            out->arr_ctx_size = el->size;
                        }
                    } else {
                        /* Array member with aggregate elements (`char m[2][2]`,
                         * `struct S0 m2[2]`), or nested designators: the value
                         * target is the WHOLE member, so a nested brace list
                         * ({ {row0}, {row1} }) iterates the elements exactly
                         * like a top-level array does (c-torture pr60017).
                         * Scalar values (elided braces) address leaves by
                         * `local` within the member. */
                        ZeroCCType full = zc_init_member_value_type(m);
                        out->abs_off = base_off + m->offset;
                        out->val_type = full;
                        out->is_scalar = false;
                        out->scalar_sz = 0;
                        out->local_leaf = local;
                        out->advance = leaves_m;
                        if (zc_matches_string_units(el->tag, utf16_string ? 2 : 1)) {
                            out->arr_ctx_off = base_off + m->offset;
                            out->arr_ctx_size = m->size;
                        } else if (el->tag == TYPE_ARRAY && el->base &&
                                   (zc_matches_string_units(el->base->tag, utf16_string ? 2 : 1))) {
                            out->arr_ctx_off = base_off + m->offset;
                            out->arr_ctx_size = m->size;
                        }
                    }
                } else if ((m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) &&
                           m->base && m->base->member_count > 0) {
                    out->abs_off = base_off + m->offset;
                    out->val_type = *m->base;
                    out->is_scalar = false;
                    out->scalar_sz = 0;
                    out->local_leaf = local;
                    out->advance = leaves_m;
                } else if (m->base && m->base->tag == TYPE_USER_0 &&
                           zero_cc_type_is_vector(m->base)) {
                    /* Sprint 537: vector member = lane aggregate; the
                     * value target is the whole member with its vector
                     * type, so a brace group iterates lanes and elided
                     * scalars address lanes by `local` (same shape as
                     * the complex member below). */
                    out->abs_off = base_off + m->offset;
                    out->val_type = *m->base;
                    out->is_scalar = false;
                    out->scalar_sz = 0;
                    out->local_leaf = local;
                    out->advance = leaves_m;
                } else if (zc_init_member_is_complex(m)) {
                    /* C99 6.7.9: complex member = two scalar halves.
                     * The value target is the whole member modeled as an
                     * array of two element scalars, so `{ re, im }` iterates
                     * the halves and a bare scalar initializes (value, 0). */
                    out->abs_off = base_off + m->offset;
                    memset(&out->val_type, 0, sizeof(out->val_type));
                    out->val_type.tag = TYPE_ARRAY;
                    out->val_type.size = m->size;
                    out->val_type.align = m->align;
                    out->val_type.array_len = 2;
                    out->val_type.is_complex = true;
                    ZeroCCType cx_el = zc_init_member_cx_elem(m);
                    out->val_type.base = zero_cc_type_alloc_base(&cx_el);
                    out->is_scalar = false;
                    out->scalar_sz = 0;
                    out->local_leaf = local;
                    out->advance = leaves_m;
                } else {
                    out->abs_off = base_off + m->offset;
                    out->val_type.tag = m->tag;
                    out->val_type.size = m->size;
                    out->val_type.align = m->align;
                    out->val_type.base = m->base;
                    out->val_type.is_half = m->is_half;
                    out->val_type.is_bf16 = m->is_bf16;
                    out->val_type.is_float128 = m->is_float128;
                    out->val_type.is_long_double = m->is_long_double;
                    zero_cc_type_set_decimal_width(&out->val_type, m->dec_width);
                    out->is_scalar = true;
                    out->scalar_sz = (m->size > 8) ? 8 : (m->size ? m->size : 4);
                    out->is_bitfield = m->is_bitfield;
                    out->bit_offset = m->bit_offset;
                    out->bit_width = m->bit_width;
                    out->advance = 1;
                }
                return true;
            }
            member_start += leaves_m;
        }
        return false;
    }
    if (t->tag == TYPE_ARRAY) {
        const ZeroCCType *el = t->base;
        if (!el || el->size == 0) return false;
        size_t per = zc_object_count_scalar_leaves(el);
        if (per <= 1) {
            /* array_len == 0: unsized array (T a[] = { ... }) - unbounded */
            if (t->array_len > 0 && *cursor >= t->array_len) return false;
            out->abs_off = base_off + (*cursor) * el->size;
            out->val_type.tag = el->tag;
            out->val_type.size = el->size;
            out->val_type.align = el->align;
            out->val_type.base = el->base;
                        out->val_type.is_half = el->is_half;
                        out->val_type.is_bf16 = el->is_bf16;
                        out->val_type.is_float128 = el->is_float128;
                        out->val_type.is_long_double = el->is_long_double;
                        zero_cc_type_set_decimal_width(&out->val_type, el->dec_width);
            out->is_scalar = true;
            out->scalar_sz = (el->size > 8) ? 8 : (el->size ? el->size : 4);
            out->advance = 1;
            if (zc_matches_string_units(el->tag, utf16_string ? 2 : 1) ||
                ((el->tag == TYPE_INT32 || el->tag == TYPE_UINT32) &&
                 tok && tok_pos < tok_count && tok[tok_pos].type == TK_STRING && tok[tok_pos].is_wide)) {
                out->arr_ctx_off = base_off;
                out->arr_ctx_size = t->size ? t->size : (t->array_len == 0 ? (size_t)-1 : 0);
            } else if (el->tag == TYPE_ARRAY && el->base &&
                       (zc_matches_string_units(el->base->tag, utf16_string ? 2 : 1) ||
                        ((el->base->tag == TYPE_INT32 || el->base->tag == TYPE_UINT32) &&
                         tok && tok_pos < tok_count && tok[tok_pos].type == TK_STRING && tok[tok_pos].is_wide))) {
                out->arr_ctx_off = base_off + (*cursor) * el->size;
                out->arr_ctx_size = el->size;
            }
        } else {
            size_t ei = *cursor / per;
            if (t->array_len > 0 && ei >= t->array_len) return false;
            out->abs_off = base_off + ei * el->size;
            out->val_type = *el;
            out->is_scalar = false;
            out->scalar_sz = 0;
            out->local_leaf = *cursor % per;
            out->advance = per;
            if (el->tag == TYPE_ARRAY && el->base &&
                (zc_matches_string_units(el->base->tag, utf16_string ? 2 : 1))) {
                out->arr_ctx_off = base_off + ei * el->size;
                out->arr_ctx_size = el->size;
            } else if ((el->tag == TYPE_STRUCT || el->tag == TYPE_UNION) && el->members &&
                       !(tok && tok_pos < tok_count && tok[tok_pos].type == TK_LBRACE)) {
                /* Member-granularity targets are for elided braces and bare
                 * strings; a '{' opens the whole element's sub-list (c-torture
                 * execute/strlen-5). */
                size_t m_start = 0;
                for (size_t mi = 0; mi < el->member_count; mi++) {
                    const ZeroCCStructMember *m = &el->members[mi];
                    if (m->is_flexible) continue;
                    size_t leaves_m = 1;
                    zc_init_member_leaf_count(m, &leaves_m);
                    if (out->local_leaf >= m_start && out->local_leaf < m_start + leaves_m) {
                        size_t local = out->local_leaf - m_start;
                        if (m->tag == TYPE_ARRAY && m->base && m->base->size > 0) {
                            const ZeroCCType *mel = m->base;
                            if (zc_matches_string_units(mel->tag, utf16_string ? 2 : 1) ||
                                ((mel->tag == TYPE_INT32 || mel->tag == TYPE_UINT32) &&
                                 tok && tok_pos < tok_count && tok[tok_pos].type == TK_STRING && tok[tok_pos].is_wide)) {
                                out->arr_ctx_off = base_off + ei * el->size + m->offset;
                                out->arr_ctx_size = m->size;
                                out->abs_off = base_off + ei * el->size + m->offset + local * mel->size;
                                out->in_member = true;
                                out->advance = leaves_m;
                            } else if (mel->tag == TYPE_ARRAY && mel->base &&
                                       (zc_matches_string_units(mel->base->tag, utf16_string ? 2 : 1))) {
                                size_t per_row = mel->array_len ? mel->array_len : 1;
                                out->arr_ctx_off = base_off + ei * el->size + m->offset + (local / per_row) * mel->size;
                                out->arr_ctx_size = mel->size;
                                out->abs_off = base_off + ei * el->size + m->offset + local * mel->base->size;
                                out->in_member = true;
                                out->advance = per_row;
                            }
                        }
                        break;
                    }
                    m_start += leaves_m;
                }
            }
        }
        return true;
    }
    if (t->tag == TYPE_USER_0 && zero_cc_type_is_vector(t)) {
        /* GNU vector: behave like a fixed-length array of lanes. */
        const ZeroCCType *el = t->base;
        if (!el || el->size == 0) return false;
        size_t per = zc_object_count_scalar_leaves(el);
        if (per <= 1) {
            if (t->array_len > 0 && *cursor >= t->array_len) return false;
            out->abs_off = base_off + (*cursor) * el->size;
            out->val_type.tag = el->tag;
            out->val_type.size = el->size;
            out->val_type.align = el->align;
            out->val_type.base = el->base;
                        out->val_type.is_half = el->is_half;
                        out->val_type.is_bf16 = el->is_bf16;
                        out->val_type.is_float128 = el->is_float128;
                        out->val_type.is_long_double = el->is_long_double;
                        zero_cc_type_set_decimal_width(&out->val_type, el->dec_width);
            out->is_scalar = true;
            out->scalar_sz = (el->size > 8) ? 8 : (el->size ? el->size : 4);
            out->advance = 1;
        } else {
            size_t ei = *cursor / per;
            if (t->array_len > 0 && ei >= t->array_len) return false;
            out->abs_off = base_off + ei * el->size;
            out->val_type = *el;
            out->is_scalar = false;
            out->scalar_sz = 0;
            out->local_leaf = *cursor % per;
            out->advance = per;
        }
        return true;
    }
    /* C99 6.7.9: a top-level complex scalar initializes from two halves:
     * `_Complex double z = { re, im };` (a bare scalar yields (v, 0) in
     * the elided-leaf path below). */
    if (zero_cc_type_is_complex(t)) {
        size_t esz = (t->size >= 2) ? t->size / 2 : (t->base ? t->base->size : 8);
        if (*cursor >= 2) return false;
        out->abs_off = base_off + *cursor * esz;
        out->val_type.tag = t->tag;
        out->val_type.size = esz;
        out->val_type.align = t->align;
        out->val_type.base = NULL;
        out->is_scalar = true;
        out->scalar_sz = (esz > 8) ? 8 : (esz ? esz : 4);
        out->advance = 1;
        return true;
    }
    if (*cursor == 0) {
        out->abs_off = base_off;
        out->val_type = *t;
        out->is_scalar = true;
        out->scalar_sz = (t->size > 8) ? 8 : (t->size ? t->size : 4);
        out->advance = 1;
        return true;
    }
    return false;
}

/* Resolve the selected leaf, not another union member at its byte offset. */
static bool zc_init_target_scalar(const ZcInitTarget *target, ZeroCCType *type) {
    if (target->is_bitfield) return false;
    ZcInitTarget next = *target;
    while (!next.is_scalar) {
        ZeroCCType t = next.val_type;
        if (t.is_complex) return false;
        size_t leaf = next.local_leaf;
        next = (ZcInitTarget){0};
        if (!zc_init_resolve_positional(&t, &leaf, 0, 0, &next, NULL, 0, 0)) return false;
        if (!next.is_scalar && next.val_type.tag == t.tag && next.val_type.base == t.base &&
            next.val_type.members == t.members && next.val_type.size == t.size) return false;
    }
    if (next.is_bitfield) return false;
    *type = next.val_type;
    return true;
}

bool zc_init_target_is_ext80(ZeroCCCompiler *c, const ZcInitTarget *target) {
    ZeroCCType type;
    return c->opts.ext80_long_double && zc_init_target_scalar(target, &type) &&
           zc_zt_is_ext80(c, &type);
}

bool zc_init_target_is_quad(ZeroCCCompiler *c, const ZcInitTarget *target) {
    ZeroCCType type;
    return zc_f128_active(c) && zc_init_target_scalar(target, &type) &&
           zc_zt_is_quad(c, &type);
}

/* Parse C99 6.7.8 designators against an object of obj_type located at
 * base_off within the outermost aggregate.
 *
 * A designator is any interleaving of member (`.name`) and element
 * (`[index]`) designators: `.a.b`, `.a[3]`, `.a[3].b`, `[5]`, `[1 ... 2]`.
 * A range `[lo ... hi]` may only appear in the final element designator;
 * the caller applies the value (or re-parses a sub-list) once per element.
 *
 * On entry *pos points at the first designator token (TK_DOT or
 * TK_LBRACKET) or at the value token (no designator).  On success *pos
 * points at the value token (any '=' already consumed) and returns true:
 *   - no designator: *has_desig stays false, *tgt zeroed;
 *   - designator: *has_desig = true, *tgt filled (abs_off is the start of
 *     the final value target; for a range that is element lo; *step holds
 *     the element stride when a range was the final element designator).
 * On a designator error a diagnostic is emitted, *pos is left at the
 * failing token, and false is returned (the caller performs recovery).
 *
 * All token access goes through c->lex.token_pos (constant-expression
 * evaluation also consumes from there); the caller passes a pointer to
 * c->lex.token_pos. */
bool zc_init_parse_designators(ZeroCCCompiler *c, size_t *pos,
                                      const ZeroCCType *obj_type, size_t base_off,
                                      ZcInitTarget *tgt, bool *has_desig,
                                      bool *is_range, int64_t *lo, int64_t *hi,
                                      size_t *step) {
    /* abs_off accumulates from the level base so recursed sub-lists
     * (base_off != 0) resolve member offsets correctly. */
    tgt->abs_off = base_off;
    tgt->val_type = *obj_type;
    tgt->is_scalar = (obj_type->tag != TYPE_STRUCT && obj_type->tag != TYPE_UNION &&
                      obj_type->tag != TYPE_ARRAY);
    tgt->scalar_sz = tgt->is_scalar ?
        ((obj_type->size > 8) ? 8 : (obj_type->size ? obj_type->size : 4)) : 0;
    tgt->advance = 0;
    tgt->union_count = 0;
    tgt->leaf_idx = 0;
    tgt->arr_ctx_off = 0;
    tgt->arr_ctx_size = 0;
    *has_desig = false;
    *is_range = false;
    *lo = 0;
    *hi = 0;
    *step = 0;

    if (c->lex.token_pos + 1 < c->lex.token_count &&
        c->lex.tokens[c->lex.token_pos].type == TK_DOT &&
        c->lex.tokens[c->lex.token_pos + 1].type == TK_IDENT) {
        *has_desig = true;
    } else if (c->lex.token_pos < c->lex.token_count &&
               c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
        *has_desig = true;
    } else if (c->lex.token_pos + 1 < c->lex.token_count &&
               c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
               c->lex.tokens[c->lex.token_pos + 1].type == TK_COLON) {
        /* GNU member designator: `field: value` */
        *has_desig = true;
    } else {
        *pos = c->lex.token_pos;
        return true;
    }

    bool desig_err = false;
    bool first_step = true;
    for (;;) {
        if ((c->lex.token_pos + 1 < c->lex.token_count &&
             c->lex.tokens[c->lex.token_pos].type == TK_DOT &&
             c->lex.tokens[c->lex.token_pos + 1].type == TK_IDENT) ||
            (c->lex.token_pos + 1 < c->lex.token_count &&
             c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
             c->lex.tokens[c->lex.token_pos + 1].type == TK_COLON)) {
            /* member designator (.field or field:) */
            bool is_colon = (c->lex.tokens[c->lex.token_pos].type == TK_IDENT);
            const char *name = is_colon ? c->lex.tokens[c->lex.token_pos].str_val : c->lex.tokens[c->lex.token_pos + 1].str_val;
            c->lex.token_pos += 2;
            ZeroCCType *cur = &tgt->val_type;
            bool found = false;
            if (cur->tag == TYPE_STRUCT || cur->tag == TYPE_UNION) {
                for (size_t mi = 0; mi < cur->member_count; mi++) {
                    if (strcmp(cur->members[mi].name, name) == 0) {
                        const ZeroCCStructMember *m = &cur->members[mi];
                        zc_init_collect_member_crossings(cur, mi, tgt->abs_off, tgt);
                        tgt->abs_off += m->offset;
                        tgt->leaf_idx += zc_init_member_leaf_start(cur, mi);
                        ZeroCCType vt = zc_init_member_value_type(m);
                        size_t adv;
                        zc_init_member_leaf_count(m, &adv);
                        tgt->val_type = vt;
                        tgt->advance = adv;
                        tgt->is_scalar = (m->tag != TYPE_STRUCT && m->tag != TYPE_UNION &&
                                          m->tag != TYPE_ARRAY);
                        tgt->scalar_sz = tgt->is_scalar ?
                            ((m->size > 8) ? 8 : (m->size ? m->size : 4)) : 0;
                        tgt->is_bitfield = tgt->is_scalar && m->is_bitfield;
                        tgt->bit_offset = tgt->is_bitfield ? m->bit_offset : 0;
                        tgt->bit_width = tgt->is_bitfield ? m->bit_width : 0;
                        if (zc_init_member_is_complex(m)) {
                            /* C99 6.7.9: complex member = two scalar halves
                             * (`.a = { re, im }`), same as positional path. */
                            memset(&tgt->val_type, 0, sizeof(tgt->val_type));
                            tgt->val_type.tag = TYPE_ARRAY;
                            tgt->val_type.size = m->size;
                            tgt->val_type.align = m->align;
                            tgt->val_type.array_len = 2;
                            tgt->val_type.is_complex = true;
                            ZeroCCType cx_el = zc_init_member_cx_elem(m);
                            tgt->val_type.base = zero_cc_type_alloc_base(&cx_el);
                            tgt->is_scalar = false;
                            tgt->scalar_sz = 0;
                        }
                        if (m->tag == TYPE_ARRAY && m->base &&
                            (m->base->tag == TYPE_INT8 || m->base->tag == TYPE_UINT8)) {
                            tgt->arr_ctx_off = base_off + (tgt->abs_off - m->offset);
                            tgt->arr_ctx_size = m->size;
                        } else if (m->tag == TYPE_ARRAY && m->base &&
                                   m->base->tag == TYPE_ARRAY && m->base->base &&
                                   (m->base->base->tag == TYPE_INT8 ||
                                    m->base->base->tag == TYPE_UINT8)) {
                            tgt->arr_ctx_off = base_off + (tgt->abs_off - m->offset);
                            tgt->arr_ctx_size = m->base->size; /* first row */
                        }
                        *lo = 0; *hi = 0; *is_range = false; *step = 0;
                        found = true;
                        break;
                    }
                }
            }
            if (!found) {
                diag_report_error_at_token(c,
                    "designated initializer names a non-existent member");
                desig_err = true;
            }
            first_step = false;
        } else if (c->lex.token_pos < c->lex.token_count &&
                   c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
            /* element designator (or [N] member designation at struct level) */
            c->lex.token_pos++; /* [ */
            int64_t dlo = zero_cc_eval_const_expr(c);
            int64_t dhi = dlo;
            bool d_range = false;
            if (c->lex.token_pos < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos].type == TK_ELLIPSIS) {
                c->lex.token_pos++;
                dhi = zero_cc_eval_const_expr(c);
                d_range = true;
            }
            if (c->lex.token_pos < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
            if (dlo < 0 || dhi < dlo) {
                diag_report_error_at_token(c,
                    "invalid range in designated initializer: %ld ... %ld",
                    (long)dlo, (long)dhi);
                desig_err = true;
            } else if (tgt->val_type.tag == TYPE_ARRAY) {
                const ZeroCCType *el = tgt->val_type.base;
                if (!el || el->size == 0) {
                    desig_err = true;
                } else if (tgt->val_type.array_len > 0 &&
                           (size_t)dhi >= tgt->val_type.array_len) {
                    diag_report_error_at_token(c,
                        "array initializer index %ld exceeds array bound %zu",
                        (long)dhi, tgt->val_type.array_len);
                    desig_err = true;
                } else {
                    size_t per = zc_object_count_scalar_leaves(el);
                    size_t arr_start = tgt->abs_off;
                    size_t arr_size = tgt->val_type.size;
                    tgt->abs_off += (size_t)dlo * el->size;
                    tgt->leaf_idx += (size_t)dlo * per;
                    ZeroCCType vt = *el;
                    tgt->val_type = vt;
                    tgt->is_scalar = (per <= 1);
                    tgt->scalar_sz = (per <= 1) ?
                        ((el->size > 8) ? 8 : (el->size ? el->size : 4)) : 0;
                    tgt->is_bitfield = false;
                    tgt->bit_offset = 0;
                    tgt->bit_width = 0;
                    tgt->advance = (per > 1) ? per : 1;
                    if (d_range) *step = el->size;
                    if (per <= 1 && (el->tag == TYPE_INT8 || el->tag == TYPE_UINT8) &&
                        arr_size >= (size_t)dlo * el->size) {
                        tgt->arr_ctx_off = arr_start + (size_t)dlo * el->size;
                        tgt->arr_ctx_size = arr_size - (size_t)dlo * el->size;
                    }
                }
                *lo = dlo; *hi = dhi; *is_range = d_range;
            } else if ((tgt->val_type.tag == TYPE_STRUCT || tgt->val_type.tag == TYPE_UNION) &&
                       first_step) {
                /* C99 6.7.9: [N] at struct level designates member N */
                if ((size_t)dlo >= tgt->val_type.member_count) {
                    diag_report_error_at_token(c,
                        "designated initializer index %ld exceeds member count",
                        (long)dlo);
                    desig_err = true;
                } else {
                    const ZeroCCStructMember *m = &tgt->val_type.members[dlo];
                    zc_init_collect_member_crossings(&tgt->val_type, (size_t)dlo, base_off, tgt);
                    tgt->abs_off = base_off + m->offset;
                    tgt->leaf_idx = zc_init_member_leaf_start(&tgt->val_type, dlo);
                        ZeroCCType vt = zc_init_member_value_type(m);
                        size_t adv;
                        zc_init_member_leaf_count(m, &adv);
                        tgt->val_type = vt;
                        tgt->advance = adv;
                        tgt->is_scalar = (m->tag != TYPE_STRUCT && m->tag != TYPE_UNION &&
                                          m->tag != TYPE_ARRAY);
                        tgt->scalar_sz = tgt->is_scalar ?
                            ((m->size > 8) ? 8 : (m->size ? m->size : 4)) : 0;
                        tgt->is_bitfield = tgt->is_scalar && m->is_bitfield;
                        tgt->bit_offset = tgt->is_bitfield ? m->bit_offset : 0;
                        tgt->bit_width = tgt->is_bitfield ? m->bit_width : 0;
                        if (zc_init_member_is_complex(m)) {
                            /* C99 6.7.9: complex member = two scalar halves
                             * (`.a = { re, im }`), same as positional path. */
                            memset(&tgt->val_type, 0, sizeof(tgt->val_type));
                            tgt->val_type.tag = TYPE_ARRAY;
                            tgt->val_type.size = m->size;
                            tgt->val_type.align = m->align;
                            tgt->val_type.array_len = 2;
                            tgt->val_type.is_complex = true;
                            ZeroCCType cx_el = zc_init_member_cx_elem(m);
                            tgt->val_type.base = zero_cc_type_alloc_base(&cx_el);
                            tgt->is_scalar = false;
                            tgt->scalar_sz = 0;
                        }
                        *lo = 0; *hi = 0; *is_range = false; *step = 0;
                }
                first_step = false;
            } else {
                diag_report_error_at_token(c,
                    "array index designator on a non-array member");
                desig_err = true;
            }
        } else {
            break;
        }
        if (desig_err) break;
    }

    if (desig_err) return false;
    /* Consume '=' after designators */
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN) c->lex.token_pos++;
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STRING &&
        c->lex.tokens[c->lex.token_pos].is_utf16 && tgt->val_type.tag == TYPE_ARRAY &&
        tgt->val_type.base && tgt->val_type.base->tag == TYPE_UINT16) {
        tgt->arr_ctx_off = tgt->abs_off;
        tgt->arr_ctx_size = tgt->val_type.size;
    }
    *pos = c->lex.token_pos;
    return true;
}

/* __float128 static-initializer patterns (quad model): exact binary128
 * bit patterns for constant initializers, so a file-scope or static
 * quad object starts with true quad bits instead of the double model's
 * low half + zeros. */
void zc_quad_from_double(double dv, uint64_t *lo_out, uint64_t *hi_out) {
    uint64_t db;
    memcpy(&db, &dv, sizeof(db));
    uint64_t sign = (db >> 63) & 1ULL;
    int de = (int)((db >> 52) & 0x7FFULL);
    uint64_t dm = db & 0xFFFFFFFFFFFFFULL;
    uint64_t hi, lo;
    if (de == 0x7FF) {           /* Inf / NaN: rebias, widen the payload */
        hi = (sign << 63) | (0x7FFFULL << 48) | (dm >> 4);
        lo = dm << 60;
    } else if (de == 0 && dm == 0) {
        hi = sign << 63;
        lo = 0;
    } else if (de == 0) {       /* subnormal double: normalize (exact) */
        int e = -1022;
        while (!(dm & (1ULL << 52))) { dm <<= 1; e--; }
        dm &= 0xFFFFFFFFFFFFFULL;
        hi = (sign << 63) | ((uint64_t)(e + 16383) << 48) | (dm >> 4);
        lo = dm << 60;
    } else {
        hi = (sign << 63) | ((uint64_t)(de - 1023 + 16383) << 48) | (dm >> 4);
        lo = dm << 60;
    }
    *lo_out = lo;
    *hi_out = hi;
}

static void zc_quad_from_i64(int64_t v, uint64_t *lo_out, uint64_t *hi_out) {
    if (v == 0) { *lo_out = 0; *hi_out = 0; return; }
    uint64_t sign = 0;
    uint64_t m;
    if (v < 0) { sign = 1; m = (uint64_t)(-(v + 1)) + 1; }
    else m = (uint64_t)v;
    int e = 63;
    while (!((m >> e) & 1ULL)) e--;
    unsigned __int128 mant = (unsigned __int128)(m & ~(1ULL << e)) << (112 - e);
    *hi_out = (sign << 63) | ((uint64_t)(e + 16383) << 48) | (uint64_t)(mant >> 64);
    *lo_out = (uint64_t)mant;
}

/* The exact binary128 pattern of a single literal token (TK_FLOAT -
 * the lexer's correctly-rounded pattern for quad suffixes, an exact
 * extension of float_val otherwise - or TK_NUM). Returns 0 for any
 * other token. */
int zc_quad_bits_from_token(const ZeroCCToken *t, uint64_t *lo_out, uint64_t *hi_out) {
    if (!t) return 0;
    if (t->type == TK_FLOAT) {
        uint8_t suf = t->int_suffix;
        if (((suf & 32) && !(suf & 1)) || (suf & 128) || (suf & 2)) {
            *lo_out = t->quad_lo;
            *hi_out = t->quad_hi;
        } else {
            zc_quad_from_double(t->float_val, lo_out, hi_out);
        }
        return 1;
    }
    if (t->type == TK_NUM) {
        /* The token carries the full uint64 pattern; a `u` suffix -
         * or an unsuffixed pattern above INT64_MAX, which can only
         * be a hex/octal literal (decimal would be a constraint
         * violation) - makes it an unsigned constant. */
        if ((t->int_suffix & 1) || (t->num_val < 0 && !(t->int_suffix & 6))) {
            zc_qf_from_u64_bits((uint64_t)t->num_val, lo_out, hi_out);
        } else {
            zc_quad_from_i64(t->num_val, lo_out, hi_out);
        }
        return 1;
    }
    return 0;
}

/* ---- __float128 constant folder (P3) ----
 * A typed recursive-descent constant evaluator over the token
 * stream, mirroring the fp/cx evaluators above but tracking each
 * subexpression's C type class (int / unsigned / float / double /
 * __float128) and applying the usual arithmetic conversions, so a
 * static initializer folds with exactly the semantics - and the
 * rounding - the C expression specifies: `0.1 + 0.2` folds in
 * double and extends exactly, `1 / 2` is integer division, and
 * `1.0Q / 3.0Q` folds in binary128 via quad_fold.h (bit-exact vs
 * the runtime __*tf3 helpers). Kinds narrower than the leaf are
 * converted exactly; quad -> double/float/int conversions use the
 * correctly-rounded ports in quad_fold.h. */

static int zc_qv_builtin_const(ZeroCCCompiler *c, const char *nm, zc_qval *v) {
    if (strncmp(nm, "__builtin_", 10) != 0) return 0;
    const char *b = nm + 10;
    int is_nans = 0, is_nan = 0;
    const char *sfx;
    if (strncmp(b, "nans", 4) == 0) { is_nans = 1; sfx = b + 4; }
    else if (strncmp(b, "nan", 3) == 0) { is_nan = 1; sfx = b + 3; }
    else if (strncmp(b, "inf", 3) == 0) { sfx = b + 3; }
    else if (c->opts.ext80_long_double && strcmp(b, "huge_vall") == 0) { sfx = b + 8; }
    else return 0;
    static const char *const ok[] = {"", "f", "l", "f16", "f32", "f64",
                                     "f128", "f32x", "f64x", "f128x", "f16b"};
    int valid = 0;
    for (size_t i = 0; i < sizeof(ok) / sizeof(ok[0]); i++) {
        if (strcmp(sfx, ok[i]) == 0) { valid = 1; break; }
    }
    if (!valid) return 0;
    if (c->opts.ext80_long_double && strcmp(sfx, "l") == 0) {
        v->kind = ZC_QV_EXT80;
        v->lo = ZC_EXT80_IMP | (is_nans ? 1 : is_nan ? ZC_EXT80_IMP >> 1 : 0);
        v->hi = ZC_EXT80_INF;
    } else if (strcmp(sfx, "f128") == 0 || strcmp(sfx, "f64x") == 0 ||
        strcmp(sfx, "f128x") == 0) {
        v->kind = ZC_QV_QUAD;
        v->lo = 0;
        v->hi = !is_nan && !is_nans ? 0x7FFF000000000000ULL
              : is_nans ? 0x7FFF400000000000ULL
                        : 0x7FFF800000000000ULL;
    } else if (strcmp(sfx, "f") == 0 || strcmp(sfx, "f32") == 0) {
        uint32_t fb = !is_nan && !is_nans ? 0x7F800000U
                    : is_nans ? 0x7F800001U : 0x7FC00000U;
        v->kind = ZC_QV_FLOAT;
        memcpy(&v->f, &fb, sizeof(fb));
    } else {
        uint64_t db = !is_nan && !is_nans ? 0x7FF0000000000000ULL
                    : is_nans ? 0x7FF0000000000001ULL
                              : 0x7FF8000000000000ULL;
        v->kind = ZC_QV_DOUBLE;
        memcpy(&v->d, &db, sizeof(db));
    }
    return 1;
}

static int zc_eval_const_quad_additive(ZeroCCCompiler *c, zc_qval *out);
static int zc_eval_const_qv_conditional(ZeroCCCompiler *c, zc_qval *out);

static int zc_eval_const_quad_primary(ZeroCCCompiler *c, zc_qval *out) {
    size_t save = c->lex.token_pos;
    zc_qval v;
    memset(&v, 0, sizeof(v));
    int neg = 0;
    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_PLUS || c->lex.tokens[c->lex.token_pos].type == TK_MINUS)) {
        if (c->lex.tokens[c->lex.token_pos].type == TK_MINUS) neg = !neg;
        c->lex.token_pos++;
    }
    if (c->lex.token_pos >= c->lex.token_count) { c->lex.token_pos = save; return 0; }
    ZeroCCTokType tt = c->lex.tokens[c->lex.token_pos].type;
    if (tt == TK_LPAREN) {
        c->lex.token_pos++;
        if (c->lex.token_pos < c->lex.token_count &&
            zero_cc_tok_is_type_start(c, c->lex.token_pos)) {
            /* Cast: convert the following unary expression. */
            ZeroCCType ct = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
            int ptr = 0;
            while (c->lex.token_pos < c->lex.token_count &&
                   c->lex.tokens[c->lex.token_pos].type == TK_STAR) { ptr = 1; c->lex.token_pos++; }
            if (ptr || c->lex.token_pos >= c->lex.token_count ||
                c->lex.tokens[c->lex.token_pos].type != TK_RPAREN) { c->lex.token_pos = save; return 0; }
            c->lex.token_pos++;
            if (!zc_eval_const_quad_primary(c, &v)) { c->lex.token_pos = save; return 0; }
            if (!zc_qv_cast(c, &ct, &v)) { c->lex.token_pos = save; return 0; }
        } else {
            if (!(c->opts.ext80_long_double ? zc_eval_const_qv_conditional(c, &v) : zc_eval_const_quad_additive(c, &v))) {
                c->lex.token_pos = save;
                return 0;
            }
            if (c->lex.token_pos >= c->lex.token_count ||
                c->lex.tokens[c->lex.token_pos].type != TK_RPAREN) { c->lex.token_pos = save; return 0; }
            c->lex.token_pos++;
        }
    } else if (tt == TK_FLOAT) {
        const ZeroCCToken *t = &c->lex.tokens[c->lex.token_pos];
        uint8_t suf = t->int_suffix;
        if (suf & 8) { c->lex.token_pos = save; return 0; } /* imaginary */
        if (((suf & 32) && !(suf & 1)) || (suf & 128) || (zc_long_double_is_binary128(c) && (suf & 2))) {
            v.kind = ZC_QV_QUAD; v.lo = t->quad_lo; v.hi = t->quad_hi;
        } else if (c->opts.ext80_long_double && (suf & 2)) {
            v.kind = ZC_QV_EXT80; v.lo = t->ext80_sig; v.hi = t->ext80_sign_exp;
        } else if ((suf & 1) && !(suf & 64)) {
            v.kind = ZC_QV_FLOAT; v.f = (float)t->float_val;
        } else {
            v.kind = ZC_QV_DOUBLE; v.d = t->float_val;
        }
        c->lex.token_pos++;
    } else if (tt == TK_NUM) {
        const ZeroCCToken *t = &c->lex.tokens[c->lex.token_pos];
        if ((t->int_suffix & 1) || (t->num_val < 0 && !(t->int_suffix & 6))) {
            v.kind = ZC_QV_UINT; v.u = (uint64_t)t->num_val;
        } else {
            v.kind = ZC_QV_INT; v.i = t->num_val;
        }
        c->lex.token_pos++;
    } else if (tt == TK_CHAR_LIT || tt == TK_TRUE || tt == TK_FALSE) {
        v.kind = ZC_QV_INT;
        v.i = tt == TK_CHAR_LIT ? (int)c->lex.tokens[c->lex.token_pos].num_val : tt == TK_TRUE;
        c->lex.token_pos++;
    } else if (tt == TK_IDENT) {
        const char *nm = c->lex.tokens[c->lex.token_pos].str_val;
        if (c->opts.ext80_long_double &&
            (strcmp(nm, "__builtin_fabsl") == 0 || strcmp(nm, "__builtin_copysignl") == 0)) {
            bool copy = strcmp(nm, "__builtin_copysignl") == 0;
            c->lex.token_pos++;
            if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos++].type != TK_LPAREN ||
                !zc_eval_const_qv_conditional(c, &v)) { c->lex.token_pos = save; return 0; }
            ZcExt80 x = zc_qv_to_ext80(&v);
            x.se &= ZC_EXT80_INF;
            if (copy) {
                zc_qval sign;
                if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos++].type != TK_COMMA ||
                    !zc_eval_const_qv_conditional(c, &sign)) { c->lex.token_pos = save; return 0; }
                x.se |= zc_qv_to_ext80(&sign).se & ZC_EXT80_SIGN;
            }
            if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos++].type != TK_RPAREN) {
                c->lex.token_pos = save;
                return 0;
            }
            v = (zc_qval){.kind = ZC_QV_EXT80, .lo = x.sig, .hi = x.se};
        } else if (zc_qv_builtin_const(c, nm, &v)) {
            c->lex.token_pos++;
            if (c->lex.token_pos < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                int pd = 1;
                c->lex.token_pos++;
                while (c->lex.token_pos < c->lex.token_count && pd > 0) {
                    if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) pd++;
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) pd--;
                    c->lex.token_pos++;
                }
            }
        } else {
            ZeroCCGlobalVar *gv = find_global_var(c, nm);
            if (gv && (zc_zt_is_quad(c, &gv->type) || zc_zt_is_ext80(c, &gv->type)) && gv->size >= 16 &&
                gv->data_offset + 16 <= c->out.data_section.length) {
                /* Earlier wide floating global: read its emitted bits. */
                const uint8_t *p = (const uint8_t *)c->out.data_section.data + gv->data_offset;
                v.kind = zc_zt_is_ext80(c, &gv->type) ? ZC_QV_EXT80 : ZC_QV_QUAD;
                v.lo = 0; v.hi = 0;
                for (int i = 0; i < 8; i++) v.lo |= (uint64_t)p[i] << (8 * i);
                for (int i = 0; i < 8; i++) v.hi |= (uint64_t)p[8 + i] << (8 * i);
                c->lex.token_pos++;
            } else {
                bool g_is_f = false;
                int64_t g_i = 0;
                double g_d = 0.0;
                if (!zc_const_global_scalar(c, nm, &g_is_f, &g_i, &g_d)) {
                    c->lex.token_pos = save; return 0;
                }
                if (g_is_f) {
                    if (gv && gv->type.tag == TYPE_FLOAT) {
                        v.kind = ZC_QV_FLOAT; v.f = (float)g_d;
                    } else {
                        v.kind = ZC_QV_DOUBLE; v.d = g_d;
                    }
                } else if (gv && (gv->type.tag == TYPE_UINT8 || gv->type.tag == TYPE_UINT16 ||
                                  gv->type.tag == TYPE_UINT32 || gv->type.tag == TYPE_UINT64)) {
                    v.kind = ZC_QV_UINT; v.u = (uint64_t)g_i;
                } else {
                    v.kind = ZC_QV_INT; v.i = g_i;
                }
                c->lex.token_pos++;
            }
        }
    } else {
        c->lex.token_pos = save; return 0;
    }
    if (neg) {
        switch (v.kind) {
        case ZC_QV_QUAD: v.hi ^= 1ULL << 63; break;
        case ZC_QV_EXT80: v.hi ^= ZC_EXT80_SIGN; break;
        case ZC_QV_DOUBLE: v.d = zc_fp_negate(v.d); break;
        case ZC_QV_FLOAT: { uint32_t fb; memcpy(&fb, &v.f, 4); fb ^= 0x80000000U; memcpy(&v.f, &fb, 4); break; }
        case ZC_QV_INT: v.i = (int64_t)(0ULL - (uint64_t)v.i); break;
        default: v.u = 0ULL - v.u; break;
        }
    }
    *out = v;
    return 1;
}

static int zc_eval_const_quad_multiplicative(ZeroCCCompiler *c, zc_qval *out) {
    size_t save = c->lex.token_pos;
    zc_qval v;
    if (!zc_eval_const_quad_primary(c, &v)) { c->lex.token_pos = save; return 0; }
    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_STAR ||
            c->lex.tokens[c->lex.token_pos].type == TK_SLASH ||
            c->lex.tokens[c->lex.token_pos].type == TK_PERCENT)) {
        ZeroCCTokType op = c->lex.tokens[c->lex.token_pos].type;
        c->lex.token_pos++;
        zc_qval r;
        if (!zc_eval_const_quad_primary(c, &r) || !zc_qv_binop(op, &v, &r, &v)) {
            c->lex.token_pos = save; return 0;
        }
    }
    *out = v;
    return 1;
}

static int zc_eval_const_quad_additive(ZeroCCCompiler *c, zc_qval *out) {
    size_t save = c->lex.token_pos;
    zc_qval v;
    if (!zc_eval_const_quad_multiplicative(c, &v)) { c->lex.token_pos = save; return 0; }
    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_PLUS ||
            c->lex.tokens[c->lex.token_pos].type == TK_MINUS)) {
        ZeroCCTokType op = c->lex.tokens[c->lex.token_pos].type;
        c->lex.token_pos++;
        zc_qval r;
        if (!zc_eval_const_quad_multiplicative(c, &r) || !zc_qv_binop(op, &v, &r, &v)) {
            c->lex.token_pos = save; return 0;
        }
    }
    *out = v;
    return 1;
}

#include "zero_cc/parser/fp_const_cond.h"

/* Evaluate the constant initializer expression starting at
 * c->lex.token_pos with the typed quad folder above and return its
 * exact binary128 pattern. On success the expression's tokens are
 * CONSUMED and 1 is returned; on failure token_pos is restored and
 * 0 is returned (the caller falls back to evaluating in double and
 * extending, which stays exact for the shapes the folder rejects,
 * e.g. constexpr calls and ternaries). */
int zc_quad_const_bits(ZeroCCCompiler *c, uint64_t *lo_out, uint64_t *hi_out) {
    size_t save = c->lex.token_pos;
    zc_qval v;
    if (!zc_eval_const_quad_additive(c, &v)) { c->lex.token_pos = save; return 0; }
    zc_qv_to_quad(&v, lo_out, hi_out);
    return 1;
}

static bool zc_qv_init_delimiter(const ZeroCCCompiler *c) {
    if (c->lex.token_pos >= c->lex.token_count) return false;
    ZeroCCTokType t = c->lex.tokens[c->lex.token_pos].type;
    return t == TK_SEMI || t == TK_COMMA || t == TK_RBRACE || t == TK_EOF;
}

int zc_ext80_const_bits(ZeroCCCompiler *c, uint64_t *sig, uint64_t *se) {
    size_t save = c->lex.token_pos;
    zc_qval v;
    if (!zc_eval_const_qv_conditional(c, &v) || !zc_qv_init_delimiter(c)) {
        c->lex.token_pos = save;
        return 0;
    }
    ZcExt80 x = zc_qv_to_ext80(&v);
    *sig = x.sig;
    *se = x.se;
    return 1;
}

/* Do not replace the established constant folder for unrelated initializers.
 * A wide token or an earlier extended object makes the typed path necessary. */
static bool zc_const_uses_ext80(ZeroCCCompiler *c) {
    for (size_t i = c->lex.token_pos; i < c->lex.token_count; i++) {
        const ZeroCCToken *t = &c->lex.tokens[i];
        if (t->type == TK_SEMI || t->type == TK_RBRACE) break;
        if (t->type == TK_FLOAT && (t->int_suffix & 2)) return true;
        if (i + 1 < c->lex.token_count &&
            ((t->type == TK_LONG && c->lex.tokens[i + 1].type == TK_DOUBLE_KW) ||
             (t->type == TK_DOUBLE_KW && c->lex.tokens[i + 1].type == TK_LONG))) return true;
        if (t->type == TK_IDENT && t->str_val[0]) {
            ZeroCCGlobalVar *g = find_global_var(c, t->str_val);
            if (g && zc_zt_is_ext80(c, &g->type)) return true;
            if (strcmp(t->str_val, "__builtin_infl") == 0 || strcmp(t->str_val, "__builtin_nanl") == 0 ||
                strcmp(t->str_val, "__builtin_nansl") == 0 || strcmp(t->str_val, "__builtin_huge_vall") == 0 ||
                strcmp(t->str_val, "__builtin_fabsl") == 0 || strcmp(t->str_val, "__builtin_copysignl") == 0) return true;
        }
    }
    return false;
}

bool zc_ext80_narrow_const(ZeroCCCompiler *c, const ZeroCCType *dst, uint64_t *lo, uint64_t *hi) {
    if (!c->opts.ext80_long_double || dst->is_complex || dst->is_decimal ||
        (!zero_cc_type_is_integer(dst) && !zero_cc_type_is_floating(dst)) ||
        (zero_cc_type_is_integer(dst) && dst->size > 8) || !zc_const_uses_ext80(c)) return false;
    size_t save = c->lex.token_pos;
    zc_qval v;
    if (!zc_eval_const_qv_conditional(c, &v) || !zc_qv_init_delimiter(c) || !zc_qv_cast(c, dst, &v)) {
        c->lex.token_pos = save;
        return false;
    }
    *lo = *hi = 0;
    switch (v.kind) {
    case ZC_QV_EXT80: case ZC_QV_QUAD: *lo = v.lo; *hi = v.hi; break;
    case ZC_QV_FLOAT: {
        uint32_t bits;
        memcpy(&bits, &v.f, sizeof bits);
        *lo = bits;
        break;
    }
    case ZC_QV_DOUBLE:
        if (dst->is_half) *lo = zero_cc_double_to_half_bits(v.d);
        else if (dst->is_bf16) *lo = zero_cc_double_to_bf16_bits(v.d);
        else memcpy(lo, &v.d, sizeof v.d);
        break;
    case ZC_QV_INT: *lo = (uint64_t)v.i; break;
    case ZC_QV_UINT: *lo = v.u; break;
    default: c->lex.token_pos = save; return false;
    }
    return true;
}

/* ---- C23 decimal constant folder ----
 * The decimal twin of the quad folder above: typed values
 * (int / unsigned / float / double / decimal) with the C23 usual
 * arithmetic conversions — a decimal operand converts the other
 * operand to the wider decimal type; binary FP is never the common
 * type of a decimal operation. Arithmetic runs on the dec_fold.h
 * port of the soft_decimal cores, so a static initializer folds
 * with exactly the runtime helpers' rounding. */

enum { ZC_DV_INT, ZC_DV_UINT, ZC_DV_FLOAT, ZC_DV_DOUBLE, ZC_DV_DEC };

typedef struct {
    int kind;
    ZcDfVal dec;     /* ZC_DV_DEC */
    int dec_width;   /* 32/64/128 when kind == ZC_DV_DEC */
    double d;        /* ZC_DV_DOUBLE */
    float f;         /* ZC_DV_FLOAT */
    int64_t i;       /* ZC_DV_INT */
    uint64_t u;      /* ZC_DV_UINT */
} zc_dval;

static const ZcDfFmt *zc_dv_fmt(int w) {
    return w == 32 ? &ZC_DF_FMT32 : w == 128 ? &ZC_DF_FMT128 : &ZC_DF_FMT64;
}

static void zc_dv_to_dec(const zc_dval *v, int w, ZcDfVal *out) {
    const ZcDfFmt *f = zc_dv_fmt(w);
    switch (v->kind) {
    case ZC_DV_DEC:
        *out = (v->dec_width == w) ? v->dec : zc_df_convert(f, v->dec);
        break;
    case ZC_DV_DOUBLE: *out = zc_df_from_double_bits(f, v->d); break;
    case ZC_DV_FLOAT: *out = zc_df_from_float_bits(f, v->f); break;
    case ZC_DV_INT:
        *out = zc_df_from_u64(f, v->i < 0 ? (uint64_t)(-(v->i + 1)) + 1 : (uint64_t)v->i, v->i < 0);
        break;
    default: *out = zc_df_from_u64(f, v->u, 0); break;
    }
}
static double zc_dv_to_double(const zc_dval *v) {
    switch (v->kind) {
    case ZC_DV_DEC: return zc_df_to_double(v->dec);
    case ZC_DV_FLOAT: return (double)v->f;
    case ZC_DV_INT: return (double)v->i;
    case ZC_DV_UINT: return (double)v->u;
    default: return v->d;
    }
}
static float zc_dv_to_float(const zc_dval *v) {
    switch (v->kind) {
    case ZC_DV_DEC: return zc_df_to_float(v->dec);
    case ZC_DV_DOUBLE: return (float)v->d;
    case ZC_DV_INT: return (float)v->i;
    case ZC_DV_UINT: return (float)v->u;
    default: return v->f;
    }
}
/* Decimal -> integer with the runtime helpers' sentinel semantics
 * (libgcc: signed targets see INT_MIN of the width on NaN/Inf/
 * overflow, unsigned targets see 0). */
static int64_t zc_dv_dec_to_i64(ZcDfVal v) {
    unsigned __int128 mag;
    if (v.cls != ZC_DF_FIN || !zc_df_fix_mag(v, &mag)) return INT64_MIN;
    if (!v.sign) {
        if (mag > (unsigned __int128)INT64_MAX) return INT64_MIN;
        return (int64_t)mag;
    }
    if (mag > (unsigned __int128)INT64_MAX + 1) return INT64_MIN;
    if (mag == (unsigned __int128)INT64_MAX + 1) return INT64_MIN;
    return -(int64_t)mag;
}
static uint64_t zc_dv_dec_to_u64(ZcDfVal v) {
    unsigned __int128 mag;
    if (v.cls != ZC_DF_FIN || v.sign || !zc_df_fix_mag(v, &mag)) return 0;
    if (mag > (unsigned __int128)UINT64_MAX) return 0;
    return (uint64_t)mag;
}
static int64_t zc_dv_to_i64(const zc_dval *v) {
    switch (v->kind) {
    case ZC_DV_DEC: return zc_dv_dec_to_i64(v->dec);
    case ZC_DV_DOUBLE: return (int64_t)v->d;
    case ZC_DV_FLOAT: return (int64_t)v->f;
    case ZC_DV_UINT: return (int64_t)v->u;
    default: return v->i;
    }
}
static uint64_t zc_dv_to_u64(const zc_dval *v) {
    switch (v->kind) {
    case ZC_DV_DEC: return zc_dv_dec_to_u64(v->dec);
    case ZC_DV_DOUBLE: return (uint64_t)v->d;
    case ZC_DV_FLOAT: return (uint64_t)v->f;
    case ZC_DV_INT: return (uint64_t)v->i;
    default: return v->u;
    }
}
static int zc_dv_nonzero(const zc_dval *v) {
    switch (v->kind) {
    case ZC_DV_DEC: return v->dec.cls != ZC_DF_FIN || v->dec.coef != 0;
    case ZC_DV_DOUBLE: return v->d != 0.0;
    case ZC_DV_FLOAT: return v->f != 0.0f;
    case ZC_DV_INT: return v->i != 0;
    default: return v->u != 0;
    }
}

static int zc_dv_cast(const ZeroCCType *t, zc_dval *v) {
    if (t->dec_width) {
        int w = t->dec_width;
        ZcDfVal dv;
        zc_dv_to_dec(v, w, &dv);
        v->kind = ZC_DV_DEC; v->dec = dv; v->dec_width = w;
        return 1;
    }
    if (t->is_float128) return 0; /* no quad class in this folder */
    if (t->is_half) {
        v->d = zc_qv_half_bits_to_double(zero_cc_double_to_half_bits(zc_dv_to_double(v)));
        v->kind = ZC_DV_DOUBLE;
        return 1;
    }
    if (t->is_bf16) {
        v->d = zero_cc_bf16_bits_to_double(zero_cc_double_to_bf16_bits(zc_dv_to_double(v)));
        v->kind = ZC_DV_DOUBLE;
        return 1;
    }
    switch (t->tag) {
    case TYPE_FLOAT:
        v->f = zc_dv_to_float(v); v->kind = ZC_DV_FLOAT; return 1;
    case TYPE_DOUBLE:
        v->d = zc_dv_to_double(v); v->kind = ZC_DV_DOUBLE; return 1;
    case TYPE_BOOL:
        v->u = zc_dv_nonzero(v) ? 1 : 0; v->kind = ZC_DV_UINT; return 1;
    case TYPE_INT8: case TYPE_INT16: case TYPE_INT32: case TYPE_INT64: case TYPE_ENUM: {
        int64_t x = zc_dv_to_i64(v);
        int bits = (int)(t->size * 8);
        if (bits < 64) {
            uint64_t m = (uint64_t)x & ((1ULL << bits) - 1);
            if (m & (1ULL << (bits - 1))) m |= ~0ULL << bits;
            x = (int64_t)m;
        }
        v->i = x; v->kind = ZC_DV_INT; return 1;
    }
    case TYPE_UINT8: case TYPE_UINT16: case TYPE_UINT32: case TYPE_UINT64: {
        uint64_t x = zc_dv_to_u64(v);
        int bits = (int)(t->size * 8);
        if (bits < 64) x &= (1ULL << bits) - 1;
        v->u = x; v->kind = ZC_DV_UINT; return 1;
    }
    default:
        return 0;
    }
}

static int zc_dv_binop(ZeroCCTokType op, const zc_dval *a, const zc_dval *b, zc_dval *r) {
    if (a->kind == ZC_DV_DEC || b->kind == ZC_DV_DEC) {
        int w = a->kind == ZC_DV_DEC ? a->dec_width : 0;
        if (b->kind == ZC_DV_DEC && b->dec_width > w) w = b->dec_width;
        const ZcDfFmt *f = zc_dv_fmt(w);
        ZcDfVal x, y;
        zc_dv_to_dec(a, w, &x);
        zc_dv_to_dec(b, w, &y);
        r->kind = ZC_DV_DEC;
        r->dec_width = w;
        switch (op) {
        case TK_PLUS: r->dec = zc_df_addsub(f, x, y, 0); return 1;
        case TK_MINUS: r->dec = zc_df_addsub(f, x, y, 1); return 1;
        case TK_STAR: r->dec = zc_df_mul(f, x, y); return 1;
        case TK_SLASH: r->dec = zc_df_div(f, x, y); return 1;
        default: return 0;
        }
    }
    static const int rank[5] = {1, 1, 2, 3, 0}; /* by ZC_DV_* kind (DEC handled above) */
    int ck = (rank[a->kind] >= rank[b->kind]) ? a->kind : b->kind;
    if (ck == ZC_DV_INT && (a->kind == ZC_DV_UINT || b->kind == ZC_DV_UINT)) ck = ZC_DV_UINT;
    switch (ck) {
    case ZC_DV_DOUBLE: {
        double x = zc_dv_to_double(a), y = zc_dv_to_double(b);
        r->kind = ZC_DV_DOUBLE;
        switch (op) {
        case TK_PLUS: r->d = x + y; return 1;
        case TK_MINUS: r->d = x - y; return 1;
        case TK_STAR: r->d = x * y; return 1;
        case TK_SLASH: r->d = x / y; return 1;
        default: return 0;
        }
    }
    case ZC_DV_FLOAT: {
        float x = zc_dv_to_float(a), y = zc_dv_to_float(b);
        r->kind = ZC_DV_FLOAT;
        switch (op) {
        case TK_PLUS: r->f = x + y; return 1;
        case TK_MINUS: r->f = x - y; return 1;
        case TK_STAR: r->f = x * y; return 1;
        case TK_SLASH: r->f = x / y; return 1;
        default: return 0;
        }
    }
    case ZC_DV_UINT: {
        uint64_t x = zc_dv_to_u64(a), y = zc_dv_to_u64(b);
        r->kind = ZC_DV_UINT;
        switch (op) {
        case TK_PLUS: r->u = x + y; return 1;
        case TK_MINUS: r->u = x - y; return 1;
        case TK_STAR: r->u = x * y; return 1;
        case TK_SLASH: if (!y) return 0; r->u = x / y; return 1;
        case TK_PERCENT: if (!y) return 0; r->u = x % y; return 1;
        default: return 0;
        }
    }
    default: { /* ZC_DV_INT */
        int64_t x = zc_dv_to_i64(a), y = zc_dv_to_i64(b);
        r->kind = ZC_DV_INT;
        switch (op) {
        case TK_PLUS: r->i = (int64_t)((uint64_t)x + (uint64_t)y); return 1;
        case TK_MINUS: r->i = (int64_t)((uint64_t)x - (uint64_t)y); return 1;
        case TK_STAR: r->i = (int64_t)((uint64_t)x * (uint64_t)y); return 1;
        case TK_SLASH:
            if (!y) return 0;
            r->i = (y == -1) ? (int64_t)(0ULL - (uint64_t)x) : x / y; return 1;
        case TK_PERCENT:
            if (!y) return 0;
            r->i = (y == -1) ? 0 : x % y; return 1;
        default: return 0;
        }
    }
    }
}

/* __builtin_{inf,nan,nans} (non-quad suffixes) as a constant. */
static int zc_dv_builtin_const(const char *nm, zc_dval *v) {
    if (strncmp(nm, "__builtin_", 10) != 0) return 0;
    const char *b = nm + 10;
    int is_nans = 0, is_nan = 0;
    const char *sfx;
    if (strncmp(b, "nans", 4) == 0) { is_nans = 1; sfx = b + 4; }
    else if (strncmp(b, "nan", 3) == 0) { is_nan = 1; sfx = b + 3; }
    else if (strncmp(b, "inf", 3) == 0) { sfx = b + 3; }
    else return 0;
    static const char *const ok[] = {"", "f", "l", "f16", "f32", "f64", "f16b"};
    int valid = 0;
    for (size_t i = 0; i < sizeof(ok) / sizeof(ok[0]); i++) {
        if (strcmp(sfx, ok[i]) == 0) { valid = 1; break; }
    }
    if (!valid) return 0;
    if (strcmp(sfx, "f") == 0 || strcmp(sfx, "f32") == 0) {
        uint32_t fb = !is_nan && !is_nans ? 0x7F800000U
                    : is_nans ? 0x7F800001U : 0x7FC00000U;
        v->kind = ZC_DV_FLOAT;
        memcpy(&v->f, &fb, sizeof(fb));
    } else {
        uint64_t db = !is_nan && !is_nans ? 0x7FF0000000000000ULL
                    : is_nans ? 0x7FF0000000000001ULL
                              : 0x7FF8000000000000ULL;
        v->kind = ZC_DV_DOUBLE;
        memcpy(&v->d, &db, sizeof(db));
    }
    return 1;
}

static int zc_eval_const_dec_additive(ZeroCCCompiler *c, zc_dval *out);

static int zc_eval_const_dec_primary(ZeroCCCompiler *c, zc_dval *out) {
    size_t save = c->lex.token_pos;
    zc_dval v;
    memset(&v, 0, sizeof(v));
    int neg = 0;
    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_PLUS || c->lex.tokens[c->lex.token_pos].type == TK_MINUS)) {
        if (c->lex.tokens[c->lex.token_pos].type == TK_MINUS) neg = !neg;
        c->lex.token_pos++;
    }
    if (c->lex.token_pos >= c->lex.token_count) { c->lex.token_pos = save; return 0; }
    ZeroCCTokType tt = c->lex.tokens[c->lex.token_pos].type;
    if (tt == TK_LPAREN) {
        c->lex.token_pos++;
        if (c->lex.token_pos < c->lex.token_count &&
            zero_cc_tok_is_type_start(c, c->lex.token_pos)) {
            ZeroCCType ct = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
            int ptr = 0;
            while (c->lex.token_pos < c->lex.token_count &&
                   c->lex.tokens[c->lex.token_pos].type == TK_STAR) { ptr = 1; c->lex.token_pos++; }
            if (ptr || c->lex.token_pos >= c->lex.token_count ||
                c->lex.tokens[c->lex.token_pos].type != TK_RPAREN) { c->lex.token_pos = save; return 0; }
            c->lex.token_pos++;
            if (!zc_eval_const_dec_primary(c, &v)) { c->lex.token_pos = save; return 0; }
            if (!zc_dv_cast(&ct, &v)) { c->lex.token_pos = save; return 0; }
        } else {
            if (!zc_eval_const_dec_additive(c, &v)) { c->lex.token_pos = save; return 0; }
            if (c->lex.token_pos >= c->lex.token_count ||
                c->lex.tokens[c->lex.token_pos].type != TK_RPAREN) { c->lex.token_pos = save; return 0; }
            c->lex.token_pos++;
        }
    } else if (tt == TK_FLOAT) {
        const ZeroCCToken *t = &c->lex.tokens[c->lex.token_pos];
        uint8_t suf = t->int_suffix;
        if (suf & 8) { c->lex.token_pos = save; return 0; } /* imaginary */
        if (t->dec_width) {
            v.kind = ZC_DV_DEC;
            v.dec_width = t->dec_width;
            if (t->dec_width == 32) v.dec = zc_df_decode32((uint32_t)t->dec_lo);
            else if (t->dec_width == 64) v.dec = zc_df_decode64(t->dec_lo);
            else {
                ZcDfBits128 bits;
                bits.lo = t->dec_lo; bits.hi = t->dec_hi;
                v.dec = zc_df_decode128(bits);
            }
        } else if (((suf & 32) && !(suf & 1)) || (suf & 128)) {
            /* __float128 literal: convert the exact binary128 value
             * to a _Decimal128 value (the widest decimal class);
             * narrower common types convert from there. */
            v.kind = ZC_DV_DEC;
            v.dec_width = 128;
            v.dec = zc_df_from_binary128(&ZC_DF_FMT128, t->quad_lo, t->quad_hi);
        } else if ((suf & 1) && !(suf & 64)) {
            v.kind = ZC_DV_FLOAT; v.f = (float)t->float_val;
        } else {
            v.kind = ZC_DV_DOUBLE; v.d = t->float_val;
        }
        c->lex.token_pos++;
    } else if (tt == TK_NUM) {
        const ZeroCCToken *t = &c->lex.tokens[c->lex.token_pos];
        if ((t->int_suffix & 1) || (t->num_val < 0 && !(t->int_suffix & 6))) {
            v.kind = ZC_DV_UINT; v.u = (uint64_t)t->num_val;
        } else {
            v.kind = ZC_DV_INT; v.i = t->num_val;
        }
        c->lex.token_pos++;
    } else if (tt == TK_CHAR_LIT) {
        v.kind = ZC_DV_INT; v.i = (int)c->lex.tokens[c->lex.token_pos].num_val;
        c->lex.token_pos++;
    } else if (tt == TK_IDENT) {
        const char *nm = c->lex.tokens[c->lex.token_pos].str_val;
        if (zc_dv_builtin_const(nm, &v)) {
            c->lex.token_pos++;
            if (c->lex.token_pos < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                int pd = 1;
                c->lex.token_pos++;
                while (c->lex.token_pos < c->lex.token_count && pd > 0) {
                    if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) pd++;
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) pd--;
                    c->lex.token_pos++;
                }
            }
        } else {
            ZeroCCGlobalVar *gv = find_global_var(c, nm);
            if (gv && gv->type.dec_width &&
                gv->data_offset + gv->type.size <= c->out.data_section.length &&
                (gv->type.size == 4 || gv->type.size == 8 || gv->type.size == 16)) {
                /* Earlier decimal global: read its emitted pattern. */
                const uint8_t *p = (const uint8_t *)c->out.data_section.data + gv->data_offset;
                uint64_t lo = 0, hi = 0;
                for (size_t i = 0; i < gv->type.size && i < 8; i++) lo |= (uint64_t)p[i] << (8 * i);
                for (size_t i = 8; i < gv->type.size; i++) hi |= (uint64_t)p[i] << (8 * (i - 8));
                v.kind = ZC_DV_DEC;
                v.dec_width = gv->type.dec_width;
                if (v.dec_width == 32) v.dec = zc_df_decode32((uint32_t)lo);
                else if (v.dec_width == 64) v.dec = zc_df_decode64(lo);
                else {
                    ZcDfBits128 bits;
                    bits.lo = lo; bits.hi = hi;
                    v.dec = zc_df_decode128(bits);
                }
                c->lex.token_pos++;
            } else if (gv && zc_zt_is_quad(c, &gv->type) && gv->size >= 16 &&
                       gv->data_offset + 16 <= c->out.data_section.length) {
                const uint8_t *p = (const uint8_t *)c->out.data_section.data + gv->data_offset;
                uint64_t lo = 0, hi = 0;
                for (int i = 0; i < 8; i++) lo |= (uint64_t)p[i] << (8 * i);
                for (int i = 0; i < 8; i++) hi |= (uint64_t)p[8 + i] << (8 * i);
                v.kind = ZC_DV_DEC;
                v.dec_width = 128;
                v.dec = zc_df_from_binary128(&ZC_DF_FMT128, lo, hi);
                c->lex.token_pos++;
            } else {
                bool g_is_f = false;
                int64_t g_i = 0;
                double g_d = 0.0;
                if (!zc_const_global_scalar(c, nm, &g_is_f, &g_i, &g_d)) {
                    c->lex.token_pos = save; return 0;
                }
                if (g_is_f) {
                    if (gv && gv->type.tag == TYPE_FLOAT) {
                        v.kind = ZC_DV_FLOAT; v.f = (float)g_d;
                    } else {
                        v.kind = ZC_DV_DOUBLE; v.d = g_d;
                    }
                } else if (gv && (gv->type.tag == TYPE_UINT8 || gv->type.tag == TYPE_UINT16 ||
                                  gv->type.tag == TYPE_UINT32 || gv->type.tag == TYPE_UINT64)) {
                    v.kind = ZC_DV_UINT; v.u = (uint64_t)g_i;
                } else {
                    v.kind = ZC_DV_INT; v.i = g_i;
                }
                c->lex.token_pos++;
            }
        }
    } else {
        c->lex.token_pos = save; return 0;
    }
    if (neg) {
        switch (v.kind) {
        case ZC_DV_DEC: v.dec.sign ^= 1; break;
        case ZC_DV_DOUBLE: v.d = zc_fp_negate(v.d); break;
        case ZC_DV_FLOAT: { uint32_t fb; memcpy(&fb, &v.f, 4); fb ^= 0x80000000U; memcpy(&v.f, &fb, 4); break; }
        case ZC_DV_INT: v.i = (int64_t)(0ULL - (uint64_t)v.i); break;
        default: v.u = 0ULL - v.u; break;
        }
    }
    *out = v;
    return 1;
}

static int zc_eval_const_dec_multiplicative(ZeroCCCompiler *c, zc_dval *out) {
    size_t save = c->lex.token_pos;
    zc_dval v;
    if (!zc_eval_const_dec_primary(c, &v)) { c->lex.token_pos = save; return 0; }
    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_STAR ||
            c->lex.tokens[c->lex.token_pos].type == TK_SLASH ||
            c->lex.tokens[c->lex.token_pos].type == TK_PERCENT)) {
        ZeroCCTokType op = c->lex.tokens[c->lex.token_pos].type;
        c->lex.token_pos++;
        zc_dval r;
        if (!zc_eval_const_dec_primary(c, &r) || !zc_dv_binop(op, &v, &r, &v)) {
            c->lex.token_pos = save; return 0;
        }
    }
    *out = v;
    return 1;
}

static int zc_eval_const_dec_additive(ZeroCCCompiler *c, zc_dval *out) {
    size_t save = c->lex.token_pos;
    zc_dval v;
    if (!zc_eval_const_dec_multiplicative(c, &v)) { c->lex.token_pos = save; return 0; }
    while (c->lex.token_pos < c->lex.token_count &&
           (c->lex.tokens[c->lex.token_pos].type == TK_PLUS ||
            c->lex.tokens[c->lex.token_pos].type == TK_MINUS)) {
        ZeroCCTokType op = c->lex.tokens[c->lex.token_pos].type;
        c->lex.token_pos++;
        zc_dval r;
        if (!zc_eval_const_dec_multiplicative(c, &r) || !zc_dv_binop(op, &v, &r, &v)) {
            c->lex.token_pos = save; return 0;
        }
    }
    *out = v;
    return 1;
}

/* BID pattern for a double value converted to the given decimal
 * width (exact conversion) — the fallback for initializer shapes
 * the decimal folder rejects. */
void zc_dec_bits_from_double(int width, double dv, uint64_t *lo_out, uint64_t *hi_out) {
    ZcDfVal v = zc_df_from_double_bits(zc_dv_fmt(width), dv);
    if (width == 32) {
        *lo_out = zc_df_encode32(&v);
        *hi_out = 0;
    } else if (width == 64) {
        *lo_out = zc_df_encode64(&v);
        *hi_out = 0;
    } else {
        ZcDfBits128 bits = zc_df_encode128(&v);
        *lo_out = bits.lo;
        *hi_out = bits.hi;
    }
}

/* Evaluate the constant initializer expression at c->lex.token_pos
 * with the typed decimal folder and return the BID pattern for
 * the given width. Consume-on-success, like zc_quad_const_bits. */
int zc_dec_const_bits(ZeroCCCompiler *c, int width, uint64_t *lo_out, uint64_t *hi_out) {
    size_t save = c->lex.token_pos;
    zc_dval v;
    if (!zc_eval_const_dec_additive(c, &v)) { c->lex.token_pos = save; return 0; }
    ZcDfVal dv;
    zc_dv_to_dec(&v, width, &dv);
    if (width == 32) {
        *lo_out = zc_df_encode32(&dv);
        *hi_out = 0;
    } else if (width == 64) {
        *lo_out = zc_df_encode64(&dv);
        *hi_out = 0;
    } else {
        ZcDfBits128 bits = zc_df_encode128(&dv);
        *lo_out = bits.lo;
        *hi_out = bits.hi;
    }
    return 1;
}

/* GNU static flexible-array initialization: a trailing flexible-array
 * member is initialized from the last nonempty top-level element of the
 * brace list and placed after the struct's
 * fixed portion, so the object's allocation must be grown by the bytes that
 * element contributes: string literal -> len+1; brace list -> item count x
 * element size; single scalar -> element size. Returns 0 when the struct has
 * no trailing flexible member or no initializer brace list is present.
 * Pure token scan (no evaluation, token_pos restored). */
size_t zc_measure_fam_init_bytes(ZeroCCCompiler *c, const ZeroCCType *st) {
    if (!st || (st->tag != TYPE_STRUCT && st->tag != TYPE_UNION) || !st->members) return 0;
    size_t fam_esz = 0, fam_index = 0;
    const char *fam_name = NULL;
    for (size_t mi = 0; mi < st->member_count; mi++) {
        const ZeroCCStructMember *m = &st->members[mi];
        if (m->is_flexible && m->tag == TYPE_ARRAY && m->base && m->base->size > 0) {
            fam_esz = m->base->size;
            fam_index = mi;
            fam_name = m->name;
        }
    }
    if (fam_esz == 0) return 0;
    if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_LBRACE) return 0;
    size_t pos = c->lex.token_pos + 1; /* past '{' */
    size_t last_start = pos, element = 0;
    int depth = 0;
    bool has_designator = false;
    while (pos < c->lex.token_count) {
        ZeroCCTokType tt = c->lex.tokens[pos].type;
        if (pos == last_start && (tt == TK_DOT ||
            (tt == TK_IDENT && pos + 1 < c->lex.token_count &&
             c->lex.tokens[pos + 1].type == TK_COLON))) has_designator = true;
        if (tt == TK_LBRACE || tt == TK_LPAREN || tt == TK_LBRACKET) depth++;
        else if (tt == TK_RBRACE || tt == TK_RPAREN || tt == TK_RBRACKET) {
            if (depth == 0) break;
            depth--;
        } else if (tt == TK_COMMA && depth == 0 && pos + 1 < c->lex.token_count &&
                   c->lex.tokens[pos + 1].type != TK_RBRACE) {
            /* A trailing comma isn't another initializer. */
            last_start = pos + 1;
            element++;
        }
        pos++;
    }
    if (!has_designator && element < fam_index) return 0;
    size_t bytes = 0;
    if (last_start < c->lex.token_count) {
        size_t p = last_start;
        /* Skip designator if present: `.fam = ...` or `fam: ...` */
        if (p < c->lex.token_count && c->lex.tokens[p].type == TK_DOT) {
            p++;
            if (p < c->lex.token_count && c->lex.tokens[p].type == TK_IDENT) {
                if (fam_name && strcmp(c->lex.tokens[p].str_val, fam_name) != 0) {
                    return 0;
                }
                p++;
            }
            if (p < c->lex.token_count && (c->lex.tokens[p].type == TK_ASSIGN || c->lex.tokens[p].type == TK_COLON)) p++;
        } else if (p + 1 < c->lex.token_count && c->lex.tokens[p].type == TK_IDENT && c->lex.tokens[p + 1].type == TK_COLON) {
            if (fam_name && strcmp(c->lex.tokens[p].str_val, fam_name) != 0) {
                return 0;
            }
            p += 2;
        }
        if (p < c->lex.token_count) {
            int tt = c->lex.tokens[p].type;
            if (tt == TK_STRING) {
                bytes = zero_cc_token_str_len(&c->lex.tokens[p]) + 1;
            } else if (tt == TK_LBRACE) {
                size_t lp = p + 1;
                int d = 0;
                size_t count = 0;
                bool any = false;
                while (lp < c->lex.token_count) {
                    ZeroCCTokType t2 = c->lex.tokens[lp].type;
                    if (t2 == TK_LBRACE || t2 == TK_LPAREN || t2 == TK_LBRACKET) {
                        if (d == 0) any = true;
                        d++;
                    } else if (t2 == TK_RBRACE || t2 == TK_RPAREN || t2 == TK_RBRACKET) {
                        if (d == 0) break;
                        d--;
                    } else if (d == 0 && t2 == TK_COMMA) {
                        if (any) count++;
                        any = false;
                    } else if (d == 0) {
                        any = true;
                    }
                    lp++;
                }
                if (any) count++;
                bytes = count * fam_esz;
            } else if (tt != TK_RBRACE) {
                bytes = fam_esz; /* single scalar (char literal / int / enum) */
            }
        }
    }
    return bytes;
}

/* Sprint 44: recursive aggregate-initializer writer for global/static
 * initializers (C99 6.7.8/6.7.9).  Fills buf[buf_off .. buf_off+obj_type.size)
 * from the brace list at c->lex.token_pos (pointing at the opening '{').
 *
 * Nested sub-aggregate designators (`.m = { .f = v }`), element designators
 * (`.m[i]`, `[i..j]` ranges), designator chains (`.a.b = v`) and elided
 * braces all resolve through the shared engine in parser/init_common.h,
 * keeping offsets identical to the AST/lowering path.
 * `data_patch_off` is the .data offset that receives data-reloc patches for
 * string pointers (element 0 of the object).
 * `fam_bytes` is the extra storage a trailing flexible-array member (C99
 * 6.7.2.1p3) may write past the struct's fixed size (0 when the object has
 * no such member or it is not initialized); the object's allocation must
 * already include it. */
bool zc_probe_cast_amp(ZeroCCCompiler *c) {
    size_t cast_probe = zc_skip_addr_prefix(c, c->lex.token_pos, NULL);
    return (cast_probe < c->lex.token_count &&
            (c->lex.tokens[cast_probe].type == TK_AMP ||
             (c->lex.tokens[cast_probe].type == TK_LOGAND && cast_probe + 1 < c->lex.token_count &&
              c->lex.tokens[cast_probe + 1].type == TK_IDENT)));
}

static bool zc_probe_cast_global_array(ZeroCCCompiler *c, size_t *out_ident_pos) {
    size_t cast_probe = c->lex.token_pos;
    while (cast_probe < c->lex.token_count && c->lex.tokens[cast_probe].type == TK_LPAREN &&
           zero_cc_tok_is_type_start(c, cast_probe + 1)) {
        size_t tp = cast_probe + 1;
        (void)zero_cc_parse_type_name_at_pos(c, &tp);
        while (tp < c->lex.token_count && c->lex.tokens[tp].type == TK_STAR) tp++;
        if (tp < c->lex.token_count && c->lex.tokens[tp].type == TK_RPAREN) {
            cast_probe = tp + 1;
        } else {
            break;
        }
    }
    if (cast_probe > c->lex.token_pos && cast_probe < c->lex.token_count &&
        c->lex.tokens[cast_probe].type == TK_IDENT) {
        ZeroCCGlobalVar *gv = find_global_var(c, c->lex.tokens[cast_probe].str_val);
        if (gv && gv->type.tag == TYPE_ARRAY) {
            if (out_ident_pos) *out_ident_pos = cast_probe;
            return true;
        }
    }
    return false;
}

/* Probe `( <pointer type> ) "string"` - a cast of a string literal to a
 * pointer at the start of a static-initializer element (e.g. `(u8 *)" "`).
 * On success *out_close receives the index of the closing ')' and the
 * string token follows it. */
static bool zc_probe_cast_str_elem(ZeroCCCompiler *c, size_t start, size_t *out_close) {
    if (start >= c->lex.token_count || c->lex.tokens[start].type != TK_LPAREN) return false;
    if (start + 1 >= c->lex.token_count || !zero_cc_tok_is_type_start(c, start + 1)) return false;
    size_t p = start + 1;
    ZeroCCType ct = zero_cc_parse_type_name_at_pos(c, &p);
    while (p < c->lex.token_count && c->lex.tokens[p].type == TK_STAR) {
        ct = zero_cc_type_ptr(&ct);
        p++;
    }
    if (ct.tag != TYPE_PTR) return false; /* only pointer casts */
    if (p + 1 >= c->lex.token_count) return false;
    if (c->lex.tokens[p].type != TK_RPAREN || c->lex.tokens[p + 1].type != TK_STRING) return false;
    /* Reject `cast("s") + N` here - the plain string branch handles the
     * offset form, and the cast+offset shape needs its own reloc offset. */
    if (p + 2 < c->lex.token_count &&
        (c->lex.tokens[p + 2].type == TK_PLUS || c->lex.tokens[p + 2].type == TK_MINUS)) return false;
    *out_close = p;
    return true;
}

/* Probe `( "string" )` (possibly nested parens) - a parenthesized
 * string literal element.  OpenSSL's OSSL_PARAM_DEFN macro wraps the
 * key in parens: `{ ("blocksize"), ... }`.  Without this branch the
 * element fell into the scalar-constant path, which baked the
 * compiler process's interned-string host address into .data with no
 * relocation (Sprint 1043).  On success *out_str is the string token
 * index and *out_end one past the closing parens. */
static bool zc_probe_paren_str_elem(ZeroCCCompiler *c, size_t start,
                                    size_t *out_str, size_t *out_end) {
    size_t p = start;
    int depth = 0;
    while (p < c->lex.token_count && c->lex.tokens[p].type == TK_LPAREN) {
        depth++;
        p++;
    }
    if (depth == 0 || p >= c->lex.token_count ||
        c->lex.tokens[p].type != TK_STRING) return false;
    *out_str = p;
    p++;
    while (depth > 0) {
        if (p >= c->lex.token_count || c->lex.tokens[p].type != TK_RPAREN)
            return false;
        depth--;
        p++;
    }
    *out_end = p;
    return true;
}

/* Probe `( <type> ) ident` - a cast of a FUNCTION designator to a pointer
 * at the start of a static-initializer element (sqlite3.c's aSyscall[]:
 * `{ "getcwd", (sqlite3_syscall_ptr)getcwd, 0 }`).  On success *out_close
 * receives the index of the closing ')' and *out_fn the function name. */
static bool zc_probe_cast_fn_elem(ZeroCCCompiler *c, size_t start, size_t *out_close, char *out_fn, size_t fn_cap) {
    if (start >= c->lex.token_count || c->lex.tokens[start].type != TK_LPAREN) return false;
    if (start + 1 >= c->lex.token_count || !zero_cc_tok_is_type_start(c, start + 1)) return false;
    size_t p = start + 1;
    (void)zero_cc_parse_type_name_at_pos(c, &p);
    while (p < c->lex.token_count && c->lex.tokens[p].type == TK_STAR) p++;
    if (p >= c->lex.token_count || c->lex.tokens[p].type != TK_RPAREN) return false;
    p++;
    if (p >= c->lex.token_count || c->lex.tokens[p].type != TK_IDENT) return false;
    if (!zero_cc_find_function(c, c->lex.tokens[p].str_val)) return false;
    *out_close = p - 1;
    if (out_fn && fn_cap > 0) {
        size_t n = strlen(c->lex.tokens[p].str_val);
        if (n >= fn_cap) n = fn_cap - 1;
        memcpy(out_fn, c->lex.tokens[p].str_val, n);
        out_fn[n] = '\0';
    }
    return true;
}


/* Sprint 781 (nginx ngx_escape_uri map): a static local referenced
 * from another static local's brace initializer (`static uint32_t
 * *map[] = { uri, args, ... }`) is not a global var; resolve it to
 * its data-section slot for a kind-4 reloc. */
static void zc_static_local_data_reloc(ZeroCCDataReloc *dr, const ZeroCCSym *sym,
                                      size_t addend) {
    dr->target_kind = 4;
    dr->rodata_offset = addend; /* kind 4: addend for text, not a .rodata offset */
    dr->target_data_offset = sym->static_data_offset + addend;
    dr->target_global_idx = -1;
    snprintf(dr->target_extern_name, sizeof(dr->target_extern_name), "%s",
             sym->static_global_name);
}

static void zc_set_named_addr_reloc(ZeroCCCompiler *c, ZeroCCDataReloc *dr,
                                    const ZcInitNamedAddr *addr, bool use_base_marker) {
    if (addr->local) {
        zc_static_local_data_reloc(dr, addr->local, addr->addend);
    } else {
        dr->target_kind = 1;
        dr->target_global_idx = (int)(addr->global - c->syms.global_vars);
        dr->target_data_offset = (use_base_marker && !addr->addend) ?
            (size_t)-1 : addr->global->data_offset + addr->addend;
    }
}

typedef enum {
    ZC_INIT_ADDR_FILE_SCALAR,
    ZC_INIT_ADDR_FILE_FUNCTION,
    ZC_INIT_ADDR_LOCAL_SCALAR,
    ZC_INIT_ADDR_BRACE,
} ZcInitAddrRoute;

typedef enum {
    ZC_INIT_ADDR_NAMED,
    ZC_INIT_ADDR_SYMBOL,
    ZC_INIT_ADDR_STRING,
    ZC_INIT_ADDR_LABEL,
    ZC_INIT_ADDR_INVALID_OFFSET,
} ZcInitAddrKind;

typedef struct {
    ZcInitAddrKind kind;
    size_t end;
    bool use_base_marker;
    union {
        ZcInitNamedAddr named;
        ZcInitSymbolAddr symbol;
        ZcInitStringAddr string;
        ZcInitLabelAddr label;
        ZcInitBadOffset bad_offset;
    } as;
} ZcInitAddress;

static bool zc_eval_file_string_addr(ZeroCCCompiler *c, size_t start,
                                     ZcInitStringAddr *out) {
    ZcAddrPrefix prefix;
    size_t pos = zc_skip_addr_prefix(c, start, &prefix);
    if (prefix.has_non_pointer_cast || pos >= c->lex.token_count ||
        c->lex.tokens[pos].type != TK_STRING) return false;
    ZcInitStringAddr addr = zc_init_string_addr(c, pos, false);
    size_t addend = 0;
    if (!zc_walk_brace_addr(c, &addr.end, 0, prefix.gdepth, 0, &prefix,
                            addr.unit, &addend) ||
        addr.end >= c->lex.token_count ||
        (c->lex.tokens[addr.end].type != TK_SEMI && c->lex.tokens[addr.end].type != TK_COMMA)) return false;
    addr.addend = (int64_t)addend;
    *out = addr;
    return true;
}

/* Parse a named operand once. Probe outer grouping and pointer casts
 * before the compatibility paths without admitting new literal forms. */
static bool zc_eval_complete_named_lvalue(ZeroCCCompiler *c, size_t start,
                                          ZcInitAddrRoute route, ZeroCCTokType stop,
                                          ZcInitNamedAddr *out, ZcInitBadOffset *bad) {
    if (start >= c->lex.token_count) return false;
    size_t atom = start;
    ZcAddrPrefix prefix;
    bool file = route == ZC_INIT_ADDR_FILE_SCALAR;
    bool brace = route == ZC_INIT_ADDR_BRACE;
    bool wrapped = c->lex.tokens[start].type == TK_LPAREN;
    if (wrapped) {
        atom = zc_skip_addr_prefix(c, start, &prefix);
        if (prefix.has_non_pointer_cast || prefix.n == (int)(sizeof(prefix.scale) / sizeof(prefix.scale[0])))
            return false;
    }
    if (atom >= c->lex.token_count || c->lex.tokens[atom].type != TK_AMP) return false;
    size_t pos = atom + 1;
    int depth = zc_init_open_lvalue_groups(c, &pos);
    if (pos >= c->lex.token_count || c->lex.tokens[pos].type != TK_IDENT) return false;
    const char *name = c->lex.tokens[pos++].str_val;
    if (strlen(name) >= 128) return false; /* keep legacy lookup for long names */
    ZeroCCSym *local = NULL;
    if (route == ZC_INIT_ADDR_LOCAL_SCALAR) local = zc_find_static_local(c, name);
    ZeroCCGlobalVar *global = local ? NULL : find_global_var(c, name);
    if (!global && route == ZC_INIT_ADDR_BRACE) local = zc_find_static_local(c, name);
    if (!global && !local) return false;
    ZcInitObjectPath path = {.type = local ? local->type : global->type, .end = pos};
    if (!zc_init_grouped_lvalue(c, &path, depth)) return false;
    size_t scale = path.type.size ? path.type.size : 1;
    ZcInitObjectPath literal = path;
    bool literal_closed = !wrapped || zc_walk_brace_addr(c, &literal.end, 0, prefix.gdepth, 0,
                                                        &prefix, scale, &literal.addend);
    if (literal_closed && zc_named_addr_ends(c, literal.end, stop)) {
        if (wrapped && (file || brace)) return false;
        path = literal;
    } else {
        const ZeroCCSym *visible = zero_cc_find_local(c, name);
        if (visible && visible != local) return false;
        if (!zc_eval_named_integer_offset(c, &path, wrapped ? &prefix : NULL, scale, stop,
                                          file || (brace && wrapped), bad)) return false;
    }
    *out = (ZcInitNamedAddr){global, local, path.end, path.addend, scale};
    return true;
}

static bool zc_stage_invalid_offset(ZcInitAddress *out, ZcInitBadOffset bad, size_t end) {
    out->kind = ZC_INIT_ADDR_INVALID_OFFSET;
    out->end = end;
    out->as.bad_offset = bad;
    return true;
}

/* Early path for complete symbolic addresses. All destinations get a
 * staged result with no output writes and no advance of the input cursor.
 * Keep each destination's existing admission rules during migration. */
static bool zc_eval_static_init_address(ZeroCCCompiler *c, ZcInitAddrRoute route,
                                        ZcInitAddress *out) {
    size_t start = c->lex.token_pos;
    if (start >= c->lex.token_count) return false;
    ZeroCCTokType tok = c->lex.tokens[start].type;
    bool local = route == ZC_INIT_ADDR_LOCAL_SCALAR || route == ZC_INIT_ADDR_BRACE;
    ZeroCCTokType stop = route == ZC_INIT_ADDR_BRACE ? TK_RBRACE : TK_SEMI;
    if (route == ZC_INIT_ADDR_FILE_SCALAR && (tok == TK_LPAREN || tok == TK_STRING) &&
        zc_eval_file_string_addr(c, start, &out->as.string)) {
        out->kind = ZC_INIT_ADDR_STRING;
        out->end = out->as.string.end;
        return true;
    }
    if ((local || (route == ZC_INIT_ADDR_FILE_SCALAR && tok == TK_IDENT)) &&
        (zc_init_member_pointer(c, start, local, false, &out->as.named) ||
         (local && zc_init_member_pointer(c, start, true, true, &out->as.named))) &&
        zc_init_finish_member_pointer(c, &out->as.named, stop)) {
        out->kind = ZC_INIT_ADDR_NAMED;
        out->end = out->as.named.end;
        out->use_base_marker = false;
        return true;
    }
    ZcInitBadOffset bad = {0};
    if (route != ZC_INIT_ADDR_FILE_FUNCTION &&
        zc_eval_complete_named_lvalue(c, start, route, stop, &out->as.named, &bad)) {
        if (bad.kind != ZC_INIT_BAD_OFFSET_NONE) return zc_stage_invalid_offset(out, bad, out->as.named.end);
        out->kind = ZC_INIT_ADDR_NAMED;
        out->end = out->as.named.end;
        out->use_base_marker = route == ZC_INIT_ADDR_BRACE;
        return true;
    }
    ZcInitDecayScope decay = route == ZC_INIT_ADDR_BRACE ? ZC_INIT_DECAY_BRACE :
        (route == ZC_INIT_ADDR_LOCAL_SCALAR ? ZC_INIT_DECAY_BLOCK : ZC_INIT_DECAY_FILE);
    size_t bad_end = 0;
    if (route != ZC_INIT_ADDR_FILE_FUNCTION &&
        (zc_eval_named_array_decay(c, start, decay, stop, &out->as.named, &bad, &bad_end) ||
         zc_eval_leading_named_offset(c, start, stop, &out->as.named, &bad))) {
        if (bad.kind != ZC_INIT_BAD_OFFSET_NONE) return zc_stage_invalid_offset(out, bad, out->as.named.end);
        out->kind = ZC_INIT_ADDR_NAMED;
        out->end = out->as.named.end;
        out->use_base_marker = false;
        return true;
    }
    if (bad.kind != ZC_INIT_BAD_OFFSET_NONE) return zc_stage_invalid_offset(out, bad, bad_end);
    if (route == ZC_INIT_ADDR_LOCAL_SCALAR) {
        ZcAddrPrefix prefix;
        size_t atom = zc_skip_addr_prefix(c, start, &prefix);
        ZcInitLabelAddr *label = &out->as.label;
        if (!prefix.has_non_pointer_cast &&
            zc_init_label_addr(c, atom, prefix.gdepth, false, label) &&
            !label->groups && label->end < c->lex.token_count &&
            (c->lex.tokens[label->end].type == stop || c->lex.tokens[label->end].type == TK_COMMA)) {
            out->kind = ZC_INIT_ADDR_LABEL;
            out->end = label->end;
            return true;
        }
    }
    if (zc_init_symbol_addr(c, start, local, stop, &out->as.symbol)) {
        out->kind = ZC_INIT_ADDR_SYMBOL;
        out->end = out->as.symbol.end;
        return true;
    }
    return false;
}

static void zc_commit_static_init_address(ZeroCCCompiler *c, const ZcInitAddress *addr,
                                           size_t patch) {
    c->lex.token_pos = addr->end;
    if (addr->kind != ZC_INIT_ADDR_INVALID_OFFSET &&
        c->out.data_reloc_count >= ZERO_CC_MAX_DATA_RELOCS) return;
    ZeroCCDataReloc dr = {.data_patch_offset = patch};
    switch (addr->kind) {
        case ZC_INIT_ADDR_INVALID_OFFSET:
            c->lex.token_pos = addr->as.bad_offset.token;
            if (addr->as.bad_offset.kind == ZC_INIT_BAD_OFFSET_RUNTIME_SIZE)
                diag_report_error_at_token(c, "initializer element is not constant: runtime sizeof");
            else if (addr->as.bad_offset.kind == ZC_INIT_BAD_OFFSET_OVERFLOW)
                diag_report_error_at_token(c, "initializer element is not constant: integer arithmetic overflow");
            else
                diag_report_error_at_token(c, "initializer element is not constant: division by zero");
            c->lex.token_pos = addr->end;
            return;
        case ZC_INIT_ADDR_NAMED:
            zc_set_named_addr_reloc(c, &dr, &addr->as.named, addr->use_base_marker);
            break;
        case ZC_INIT_ADDR_SYMBOL: dr = zc_init_symbol_reloc(&addr->as.symbol, patch); break;
        case ZC_INIT_ADDR_STRING:
            zc_record_init_string_addr(c, &addr->as.string, patch, ZC_INIT_STRING_SPLIT);
            return;
        case ZC_INIT_ADDR_LABEL: dr = zc_init_label_reloc(&addr->as.label, patch, 0); break;
    }
    zc_record_static_init_reloc(c, &dr);
}

bool zc_file_address_init(ZeroCCCompiler *c, size_t patch_offset, size_t width, bool function_decl) {
    ZcInitAddress addr;
    ZcInitAddrRoute route = function_decl ? ZC_INIT_ADDR_FILE_FUNCTION : ZC_INIT_ADDR_FILE_SCALAR;
    if (!zc_eval_static_init_address(c, route, &addr)) return false;
    for (size_t i = 0; i < width; i++) zero_cc_emit_u8(&c->out.data_section, 0);
    zc_commit_static_init_address(c, &addr, patch_offset);
    return true;
}

static void zc_init_cursor_leaf(size_t *cursor, bool has_desig, const ZcInitTarget *tgt) {
    zc_init_advance_cursor(cursor, has_desig, tgt, has_desig ? 1 : tgt->advance);
}

/* Detect a bare (optionally parenthesized) read of an automatic
 * arithmetic object. Do not scan into operators or sizeof operands:
 * those need the full constant-expression rules, not token guessing. */
static bool zc_static_record_auto_value(ZeroCCCompiler *c, size_t *end) {
    size_t pos = c->lex.token_pos;
    int groups = zc_init_open_lvalue_groups(c, &pos);
    if (pos >= c->lex.token_count || c->lex.tokens[pos].type != TK_IDENT) return false;
    const char *name = c->lex.tokens[pos++].str_val;
    while (groups-- > 0) {
        if (pos >= c->lex.token_count || c->lex.tokens[pos].type != TK_RPAREN) return false;
        pos++;
    }
    if (pos >= c->lex.token_count || (c->lex.tokens[pos].type != TK_COMMA &&
                                     c->lex.tokens[pos].type != TK_RBRACE)) return false;
    ZeroCCSym *local = zero_cc_find_local(c, name);
    /* GNU C can accept const automatic objects with constant initializers.
     * This narrow check does not prove whether a const object qualifies. */
    if (!local || local->is_static_local || local->is_extern || local->is_const ||
        local->type.is_const || local->type.is_constexpr ||
        !zero_cc_type_is_arithmetic(&local->type) || zero_cc_find_enum_const(c, name)) return false;
    *end = pos;
    return true;
}

static void zc_emit_brace_init_global_impl(ZeroCCCompiler *c, ZeroCCType obj_type,
                                           uint8_t *buf, size_t buf_off, size_t buf_cap,
                                           size_t data_patch_off, size_t *cursor, size_t fam_bytes,
                                           ZcUnionTracker *tracker, bool check_auto_values);

static void zc_emit_brace_init_static(ZeroCCCompiler *c, ZeroCCType obj_type,
                                     uint8_t *buf, size_t buf_off, size_t buf_cap,
                                     size_t data_patch_off, size_t *cursor, size_t fam_bytes,
                                     bool check_auto_values) {
    ZcUnionTracker tracker;
    zc_union_tracker_init(&tracker);
    zc_emit_brace_init_global_impl(c, obj_type, buf, buf_off, buf_cap,
                                   data_patch_off, cursor, fam_bytes, &tracker, check_auto_values);
    zc_union_tracker_free(&tracker);
}

void zero_cc_emit_brace_init_global(ZeroCCCompiler *c, ZeroCCType obj_type,
                                    uint8_t *buf, size_t buf_off, size_t buf_cap,
                                    size_t data_patch_off, size_t *cursor, size_t fam_bytes) {
    zc_emit_brace_init_static(c, obj_type, buf, buf_off, buf_cap,
                              data_patch_off, cursor, fam_bytes, false);
}

/* Reserve the patch destination before evaluating nested brace leaves.
 * A nested compound literal may grow the data buffer, so materialize
 * bytes in scratch storage and reacquire the data pointer afterward. */
bool zc_materialize_brace_compound(ZeroCCCompiler *c, ZeroCCType type, const char *name,
                                   size_t brace_token, ZcInitCompoundStorage *out) {
    c->lex.token_pos = brace_token;
    size_t size = type.size ? type.size : 8;
    size_t align = type.align ? type.align : 8;
    size_t pad = (align - c->out.data_section.length % align) % align;
    for (size_t i = 0; i < pad; i++) zero_cc_emit_u8(&c->out.data_section, 0);
    size_t off = c->out.data_section.length;
    uint8_t *scratch = calloc(size, 1);
    if (!scratch) {
        diag_report_error_at_token(c, "out of memory initializing compound record");
        return false;
    }
    zero_cc_buf_put_bytes(&c->out.data_section, scratch, size);
    size_t cursor = 0;
    zero_cc_emit_brace_init_global(c, type, scratch, 0, size, off, &cursor, 0);
    memcpy(c->out.data_section.data + off, scratch, size);
    free(scratch);
    *out = (ZcInitCompoundStorage){off, add_global_var(c, name, type, off, size, true, true)};
    return true;
}

void zc_record_compound_address(ZeroCCCompiler *c, ZcInitCompoundStorage storage,
                                size_t addend, size_t patch) {
    ZeroCCDataReloc dr = {.data_patch_offset = patch, .target_kind = 1,
        .target_data_offset = storage.offset + addend, .target_global_idx = storage.global_index};
    zc_record_static_init_reloc(c, &dr);
}

static void zc_emit_brace_init_global_impl(ZeroCCCompiler *c, ZeroCCType obj_type,
                                           uint8_t *buf, size_t buf_off, size_t buf_cap,
                                           size_t data_patch_off, size_t *cursor, size_t fam_bytes,
                                           ZcUnionTracker *tracker, bool check_auto_values) {
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) c->lex.token_pos++;
    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) {
        size_t iter_start = c->lex.token_pos;
        size_t cast_str_close = 0;
        size_t paren_str_idx = 0, paren_str_end = 0;
        ZcInitAddress shared_addr;
        char fn_probe_name[128];
        bool has_desig = false;
        bool is_range = false;
        int64_t desig_lo = 0, desig_hi = 0;
        size_t step = 0;
        size_t clit_t_pos = 0, clit_b_pos = 0;
        ZcInitTarget tgt;
        memset(&tgt, 0, sizeof(tgt));
        if (!zc_init_parse_designators(c, &c->lex.token_pos, &obj_type, buf_off, &tgt,
                                       &has_desig, &is_range, &desig_lo, &desig_hi, &step)) {
            int depth = 0;
            while (c->lex.token_pos < c->lex.token_count) {
                if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) depth++;
                else if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) {
                    if (depth == 0) break;
                    depth--;
                }
                c->lex.token_pos++;
            }
            break;
        }
        if (!has_desig) {
            size_t cur = cursor ? *cursor : 0;
            if (!zc_init_resolve_positional(&obj_type, &cur, buf_off, fam_bytes, &tgt,
                                            c->lex.tokens, c->lex.token_pos, c->lex.token_count)) {
                /* Excess elements: warn, stop (the rest stays zero). */
                diag_report_warning_at_token(c, "excess elements in aggregate initializer");
                int depth = 0;
                while (c->lex.token_pos < c->lex.token_count) {
                    if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) depth++;
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) {
                        if (depth == 0) break;
                        depth--;
                    }
                    c->lex.token_pos++;
                }
                break;
            }
            if (cursor) *cursor = cur;
        }

        /* Sprint 932: union member switch reinitializes the union. */
        zc_global_apply_union_switch(
            c, tracker, &tgt,
            c->lex.token_pos < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos].type == TK_LBRACE,
            buf, buf_cap, data_patch_off);

        size_t auto_end;
        if (check_auto_values && zc_static_record_auto_value(c, &auto_end)) {
            diag_report_error_at_token(c, "initializer element is not constant: reads an automatic object");
            c->lex.token_pos = auto_end + (c->lex.tokens[auto_end].type == TK_COMMA);
            zc_init_cursor_leaf(cursor, has_desig, &tgt);
            continue;
        }

        if (tgt.val_type.is_complex && tgt.abs_off <= buf_cap && tgt.val_type.size <= buf_cap - tgt.abs_off &&
            zc_encode_complex_init(c, &tgt.val_type, buf + tgt.abs_off, buf_cap - tgt.abs_off)) {
            size_t count = is_range ? (size_t)(desig_hi - desig_lo) + 1 : 1;
            for (size_t i = 1; i < count && step && i <= (buf_cap - tgt.abs_off - tgt.val_type.size) / step; i++) {
                memcpy(buf + tgt.abs_off + i * step, buf + tgt.abs_off, tgt.val_type.size);
            }
            if (cursor) {
                zc_init_advance_cursor(cursor, has_desig, &tgt, has_desig ? count * tgt.advance : tgt.advance);
            }
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                c->lex.token_pos++;
            }
            continue;
        }

        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
            /* Sub-aggregate value; transparent only for POSITIONAL scalar
             * targets (grouping braces, C99 6.7.9).  Designated scalar
             * targets (`.arr[i] = { v }`) take the sub-list path so that
             * ranges re-apply the value per element. */
            bool transparent = tgt.is_scalar && !has_desig;
            ZeroCCType sub_type = transparent ? obj_type : tgt.val_type;
            size_t sub_start = c->lex.token_pos;
            size_t sub_cursor = 0;
            zc_emit_brace_init_global_impl(c, sub_type, buf,
                                           transparent ? buf_off : tgt.abs_off,
                                           buf_cap, data_patch_off,
                                           transparent ? cursor : &sub_cursor,
                                           fam_bytes, tracker, check_auto_values);
            if (cursor && !transparent) {
                size_t cnt = is_range ? (size_t)(desig_hi - desig_lo + 1) : 1;
                zc_init_advance_cursor(cursor, has_desig, &tgt, has_desig ? cnt * tgt.advance : tgt.advance);
            }
            if (is_range && !transparent) {
                for (int64_t k = desig_lo + 1; k <= desig_hi; k++) {
                    c->lex.token_pos = sub_start;
                    sub_cursor = 0;
                    if (tgt.val_type.tag == TYPE_UNION)
                        zc_global_apply_union_whole(
                            c, tracker, &tgt.val_type,
                            tgt.abs_off + (size_t)(k - desig_lo) * step,
                            buf, buf_cap, data_patch_off);
                    zc_emit_brace_init_global_impl(c, sub_type, buf,
                                                   tgt.abs_off + (size_t)(k - desig_lo) * step,
                                                   buf_cap, data_patch_off, &sub_cursor,
                                                   fam_bytes, tracker, check_auto_values);
                }
            }
        } else if (c->lex.token_pos < c->lex.token_count &&
                   c->lex.tokens[c->lex.token_pos].type == TK_STRING &&
                   !(c->lex.token_pos + 2 < c->lex.token_count &&
                     c->lex.tokens[c->lex.token_pos + 1].type == TK_PLUS &&
                     c->lex.tokens[c->lex.token_pos + 2].type == TK_NUM)) {
            if (tgt.arr_ctx_size > 0) {
                /* String into a char / wchar_t array: copy (NUL-terminated when it
                 * fits), starting at the value target. */
                const ZeroCCToken *stk = &c->lex.tokens[c->lex.token_pos];
                const char *sv = stk->allocated_str ? stk->allocated_str : stk->str_val;
                size_t sl = zero_cc_token_str_len(stk);
                size_t term_sz = zc_token_string_width(stk);
                size_t off_in_ctx = (tgt.abs_off >= tgt.arr_ctx_off) ?
                    (tgt.abs_off - tgt.arr_ctx_off) : 0;
                size_t cap = (off_in_ctx < tgt.arr_ctx_size) ?
                    (tgt.arr_ctx_size - off_in_ctx) : 0;
                size_t copy = (sl + term_sz <= cap) ? (sl + term_sz) : cap;
                size_t base = tgt.abs_off;
                for (size_t bi = 0; bi < copy; bi++) {
                    if (base + bi < buf_cap) buf[base + bi] = (bi < sl) ? (uint8_t)sv[bi] : 0;
                }
                c->lex.token_pos++;
                if (cursor) {
                    /* A string fully consumes an aggregate char-array
                     * target (row / member) and a char-array member; into
                     * a top-level char-array element it consumes just the
                     * copied elements. */
                    size_t elem_step = term_sz;
                    size_t str_adv = tgt.is_scalar ?
                        (tgt.in_member ? (tgt.arr_ctx_size / elem_step) : (copy / elem_step)) : tgt.advance;
                    zc_init_advance_cursor(cursor, has_desig, &tgt, str_adv);
                }
            } else if (tgt.val_type.tag == TYPE_PTR ||
                       (tgt.is_scalar && tgt.val_type.tag == TYPE_INT64 &&
                        obj_type.tag == TYPE_ARRAY &&
                        obj_type.base && obj_type.base->tag == TYPE_PTR)) {
                /* Pointer element: string literal -> rodata address patched
                 * by a data reloc (the slot stays zero until patched). */
                ZcInitStringAddr string = zc_init_string_addr(c, c->lex.token_pos, false);
                c->lex.token_pos = string.end;
                zc_record_init_string_addr(c, &string, data_patch_off + tgt.abs_off,
                                           ZC_INIT_STRING_KEEP_LITERAL);
                zc_init_cursor_leaf(cursor, has_desig, &tgt);
            } else {
                c->lex.token_pos++;
                if (cursor) {
                    zc_init_advance_cursor(cursor, has_desig, &tgt, 1);
                }
            }
        } else if (c->lex.token_pos + 2 < c->lex.token_count &&
               c->lex.tokens[c->lex.token_pos + 1].type == TK_PLUS &&
               ((c->lex.tokens[c->lex.token_pos].type == TK_STRING &&
                 c->lex.tokens[c->lex.token_pos + 2].type == TK_NUM) ||
                (c->lex.tokens[c->lex.token_pos].type == TK_NUM &&
                 c->lex.tokens[c->lex.token_pos + 2].type == TK_STRING)) &&
               (tgt.val_type.tag == TYPE_PTR ||
                (tgt.is_scalar && tgt.val_type.tag == TYPE_INT64 &&
                 obj_type.tag == TYPE_ARRAY &&
                 obj_type.base && obj_type.base->tag == TYPE_PTR))) {
        /* C99 6.6 pointer constant expression with an integer offset
         * ("foo" + 1, c-torture pr53084): the string's rodata address
         * is only known at emit time, so emit it as a data reloc with
         * target_data_offset carrying the offset. */
        size_t str_idx = (c->lex.tokens[c->lex.token_pos].type == TK_STRING) ?
            c->lex.token_pos : c->lex.token_pos + 2;
        int64_t off = c->lex.tokens[c->lex.token_pos + ((str_idx == c->lex.token_pos) ? 2 : 0)].num_val;
        ZcInitStringAddr string = zc_init_string_addr(c, str_idx, false);
        string.addend = off * (int64_t)string.unit;
        c->lex.token_pos += 3; /* N + "str" | "str" + N */
        zc_record_init_string_addr(c, &string, data_patch_off + tgt.abs_off,
                                   ZC_INIT_STRING_KEEP_LITERAL);
        zc_init_cursor_leaf(cursor, has_desig, &tgt);
        } else if (tgt.val_type.tag == TYPE_PTR &&
                   zc_eval_static_init_address(c, ZC_INIT_ADDR_BRACE, &shared_addr)) {
            zc_commit_static_init_address(c, &shared_addr, data_patch_off + tgt.abs_off);
            zc_init_cursor_leaf(cursor, has_desig, &tgt);
        } else if ((c->lex.tokens[c->lex.token_pos].type == TK_AMP ||
                    (c->lex.tokens[c->lex.token_pos].type == TK_LOGAND && c->lex.token_pos + 1 < c->lex.token_count && c->lex.tokens[c->lex.token_pos + 1].type == TK_IDENT) ||
                   (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN && zc_probe_cast_amp(c))) &&
                   !zc_probe_clit_init(c, c->lex.token_pos, NULL, NULL) &&
                   !(zero_cc_type_is_integer(&tgt.val_type) &&
                     zc_probe_null_member_offset(c, c->lex.token_pos))) {
            /* Casts/grouping around the address (Sprint 831); Sprint
             * 840 records the prefix so a trailing +/- scales by its
             * left operand's type. */
            ZcAddrPrefix pfx;
            c->lex.token_pos = zc_skip_addr_prefix(c, c->lex.token_pos, &pfx);
            int gdepth = pfx.gdepth;
            ZcInitLabelAddr label;
            if (zc_init_label_addr(c, c->lex.token_pos, gdepth, true, &label)) {
                c->lex.token_pos = label.end;
                if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                    ZeroCCDataReloc dr = zc_init_label_reloc(&label, data_patch_off + tgt.abs_off,
                                                               tgt.scalar_sz);
                    zc_record_static_init_reloc(c, &dr);
                }
                zc_init_cursor_leaf(cursor, has_desig, &tgt);
            } else {
            size_t ap = c->lex.token_pos + 1; /* past '&' */
            int pdepth = 0;
            while (ap < c->lex.token_count && c->lex.tokens[ap].type == TK_LPAREN) {
                pdepth++;
                ap++;
            }
            if (ap < c->lex.token_count && c->lex.tokens[ap].type == TK_STRING) {
                ZcInitStringAddr addr = zc_init_string_addr(c, ap, true);
                size_t addoff = addr.addend > 0 ? (size_t)addr.addend : 0;
                zc_finish_brace_addr(c, addr.end, pdepth, gdepth, pdepth, &pfx, 1, &addoff);
                addr.addend = (int64_t)addoff;
                zc_record_init_string_addr(c, &addr, data_patch_off + tgt.abs_off,
                                           ZC_INIT_STRING_SPLIT);
                zc_init_cursor_leaf(cursor, has_desig, &tgt);
            } else if (ap < c->lex.token_count && c->lex.tokens[ap].type == TK_IDENT) {
                char refn[128];
                snprintf(refn, sizeof(refn), "%s", c->lex.tokens[ap].str_val);
                ZeroCCGlobalVar *rgv = find_global_var(c, refn);
                ZeroCCSym *rsl = rgv ? NULL : zc_find_static_local(c, refn);
                ZeroCCFunction *rfn = (rgv || rsl) ? NULL : zero_cc_find_function(c, refn);
                ZcInitObjectPath path = {.end = ap + 1,
                    .type = rgv ? rgv->type : (rsl ? rsl->type :
                            (rfn ? rfn->return_type : zero_cc_type_plain_char(c)))};
                /* Parentheses may close between selectors, as in
                 * &(head).first (TAILQ_HEAD_INITIALIZER). */
                int pdepth0 = pdepth;
                size_t scale;
                ZcInitNamedAddr addr;
                if (zc_init_named_grouped_addr(c, rgv, rsl, path.end, pdepth, &addr)) {
                    pdepth = 0;
                    path.end = addr.end;
                    path.addend = addr.addend;
                    scale = addr.scale;
                } else {
                    for (;;) {
                        zc_close_addr_parens(c, &path.end, &pdepth, &gdepth);
                        if (zc_init_object_selector(c, &path, ZC_INIT_SELECT_BRACE) <= 0) break;
                    }
                    scale = path.type.size ? path.type.size : 1;
                }
                size_t addoff = path.addend;
                zc_finish_brace_addr(c, path.end, pdepth, gdepth, pdepth0, &pfx, scale, &addoff);
                if (rsl || rgv) {
                    if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                        ZeroCCDataReloc dr = {.data_patch_offset = data_patch_off + tgt.abs_off};
                        addr = (ZcInitNamedAddr){rgv, rsl, path.end, addoff, scale};
                        zc_set_named_addr_reloc(c, &dr, &addr, true);
                        zc_record_static_init_reloc(c, &dr);
                    }
                } else {
                    /* Extern object or function symbol */
                    if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                        ZeroCCDataReloc dr = {0};
                        dr.data_patch_offset = data_patch_off + tgt.abs_off;
                        dr.target_kind = (rfn && !rfn->is_object) ? 3 : 2;
                        dr.target_data_offset = addoff;
                        dr.target_global_idx = -1;
                        snprintf(dr.target_extern_name, sizeof(dr.target_extern_name), "%s", refn);
                        zc_record_static_init_reloc(c, &dr);
                    }
                }
                zc_init_cursor_leaf(cursor, has_desig, &tgt);
            } else {
                c->lex.token_pos = ap;
            }
            }
        } else if (c->lex.token_pos < c->lex.token_count &&
                   ((c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                     (find_global_var(c, c->lex.tokens[c->lex.token_pos].str_val) ||
                      zc_find_static_local(c, c->lex.tokens[c->lex.token_pos].str_val)) &&
                     (tgt.val_type.tag == TYPE_PTR || tgt.scalar_sz == 8 ||
                      (find_global_var(c, c->lex.tokens[c->lex.token_pos].str_val) &&
                       find_global_var(c, c->lex.tokens[c->lex.token_pos].str_val)->type.tag == TYPE_ARRAY) ||
                      (zc_find_static_local(c, c->lex.tokens[c->lex.token_pos].str_val) &&
                       zc_find_static_local(c, c->lex.tokens[c->lex.token_pos].str_val)->type.tag == TYPE_ARRAY))) ||
                    (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN &&
                     !zc_probe_clit_init(c, c->lex.token_pos, NULL, NULL) &&
                     (tgt.val_type.tag == TYPE_PTR || tgt.scalar_sz == 8) &&
                     zc_probe_cast_global_array(c, &c->lex.token_pos)))) {
            /* Global array or variable decay to pointer in aggregate initializer (C99 6.3.2.1p3) */
            char refn[128];
            snprintf(refn, sizeof(refn), "%s", c->lex.tokens[c->lex.token_pos].str_val);
            ZeroCCGlobalVar *rgv = find_global_var(c, refn);
            ZeroCCSym *rsl = rgv ? NULL : zc_find_static_local(c, refn);
            c->lex.token_pos++;
            size_t addoff = 0;
            if ((rgv || rsl) && c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                ZeroCCType rtt = rgv ? rgv->type : rsl->type;
                int64_t resz = (rtt.tag == TYPE_ARRAY && rtt.base && rtt.base->size > 0) ?
                    (int64_t)rtt.base->size : (int64_t)(rtt.size > 0 ? rtt.size : 8);
                c->lex.token_pos++; /* past '[' */
                int64_t n = zero_cc_eval_const_expr(c);
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                if (n > 0) addoff = (size_t)(n * resz);
            }
            if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                ZeroCCDataReloc dr = {0};
                dr.data_patch_offset = data_patch_off + tgt.abs_off;
                if (rsl) {
                    zc_static_local_data_reloc(&dr, rsl, addoff);
                } else {
                    dr.target_kind = 1; /* global variable target */
                    dr.target_data_offset = rgv->data_offset + addoff;
                    dr.target_global_idx = (int)(rgv - c->syms.global_vars);
                }
                zc_record_static_init_reloc(c, &dr);
            }
            zc_init_cursor_leaf(cursor, has_desig, &tgt);
        } else if (c->lex.token_pos < c->lex.token_count &&
                   c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                   zero_cc_find_function(c, c->lex.tokens[c->lex.token_pos].str_val)) {
            /* Function name as a pointer member initializer (C99 6.7.9: a
             * function designator decays to a pointer).  Emit a kind-3
             * data reloc against the function symbol (c-torture
             * execute/ieee/fp-cmp-5/8: `static struct { int (*pos)(...); }
             * t[] = { { f, g }, ... };`). */
            char fnm[128];
            snprintf(fnm, sizeof(fnm), "%s", c->lex.tokens[c->lex.token_pos].str_val);
            ZeroCCFunction *rfn = zero_cc_find_function(c, fnm);
            c->lex.token_pos++;
            if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                ZeroCCDataReloc dr = {0};
                dr.data_patch_offset = data_patch_off + tgt.abs_off;
                dr.target_kind = (rfn && rfn->is_object) ? 2 : 3;
                dr.target_global_idx = -1;
                snprintf(dr.target_extern_name, sizeof(dr.target_extern_name), "%s", fnm);
                zc_record_static_init_reloc(c, &dr);
            }
            zc_init_cursor_leaf(cursor, has_desig, &tgt);
        } else if (zc_probe_clit_init(c, c->lex.token_pos, &clit_t_pos, &clit_b_pos)) {
            /* Compound literal in aggregate initializer (c-torture compile/init-1, compile/pr64067) */
            size_t tp = clit_t_pos;
            ZeroCCType clit_type = zero_cc_parse_type_name_at_pos(c, &tp);
            while (tp < c->lex.token_count && c->lex.tokens[tp].type == TK_STAR) {
                clit_type = zero_cc_type_ptr(&clit_type);
                tp++;
            }
            static int s_anon_clit_g_id = 0;
            char anon_name[48];
            snprintf(anon_name, sizeof(anon_name), "__clit_anon_g_%d", s_anon_clit_g_id++);

            ZcInitCompoundStorage storage;
            if (!zc_materialize_brace_compound(c, clit_type, anon_name, clit_b_pos, &storage)) return;

            size_t extra_offset = 0;
            ZeroCCType cur_t = clit_type;
            while (c->lex.token_pos < c->lex.token_count) {
                if (c->lex.tokens[c->lex.token_pos].type == TK_DOT || c->lex.tokens[c->lex.token_pos].type == TK_ARROW) {
                    bool is_arrow = (c->lex.tokens[c->lex.token_pos].type == TK_ARROW);
                    c->lex.token_pos++;
                    if (is_arrow && cur_t.tag == TYPE_PTR && cur_t.base) cur_t = *cur_t.base;
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                        const char *mn = c->lex.tokens[c->lex.token_pos].str_val;
                        c->lex.token_pos++;
                        bool mfound = false;
                        if (cur_t.tag == TYPE_STRUCT || cur_t.tag == TYPE_UNION) {
                            for (size_t mi = 0; mi < cur_t.member_count; mi++) {
                                if (strcmp(cur_t.members[mi].name, mn) == 0) {
                                    extra_offset += cur_t.members[mi].offset;
                                    if (cur_t.members[mi].base) cur_t = *cur_t.members[mi].base;
                                    else cur_t.tag = cur_t.members[mi].tag;
                                    mfound = true;
                                    break;
                                }
                            }
                        }
                        if (!mfound) break;
                    } else {
                        break;
                    }
                } else if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                    c->lex.token_pos++;
                    int64_t idx = zero_cc_eval_const_expr(c);
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                    size_t elsz = (cur_t.base && cur_t.base->size > 0) ? cur_t.base->size : 4;
                    extra_offset += (size_t)idx * elsz;
                    if (cur_t.base) cur_t = *cur_t.base;
                } else if (c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
                    c->lex.token_pos++;
                } else {
                    break;
                }
            }

            if (tgt.val_type.tag != TYPE_PTR) {
                /* Sprint 537: a compound literal initializing a
                 * non-pointer member/element (vector, struct, scalar
                 * via a member/index suffix) copies its object bytes
                 * into the target; only a pointer target takes the
                 * anonymous object's address. Storing the address
                 * reloc unconditionally put pointer bytes where the
                 * vector/struct value belonged. */
                size_t copy_sz = cur_t.size ? cur_t.size : tgt.val_type.size;
                if (tgt.val_type.size && copy_sz > tgt.val_type.size)
                    copy_sz = tgt.val_type.size;
                if (tgt.abs_off < buf_cap && copy_sz > buf_cap - tgt.abs_off)
                    copy_sz = buf_cap - tgt.abs_off;
                if (storage.offset + extra_offset + copy_sz <=
                    c->out.data_section.length) {
                    memcpy(buf + tgt.abs_off,
                           (uint8_t *)c->out.data_section.data +
                               storage.offset + extra_offset,
                           copy_sz);
                }
            } else {
                for (size_t b = 0; b < 8 && tgt.abs_off + b < buf_cap; b++) {
                    buf[tgt.abs_off + b] = 0;
                }
                zc_record_compound_address(c, storage, extra_offset, data_patch_off + tgt.abs_off);
            }
            if (cursor) {
                zc_init_advance_cursor(cursor, has_desig, &tgt, tgt.advance);
            }
        } else if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN &&
                   zc_probe_cast_fn_elem(c, c->lex.token_pos, &cast_str_close, fn_probe_name, sizeof(fn_probe_name))) {
            /* Cast of a function designator to a pointer member:
             * `{ ..., (T)fn, ... }` - the designator decays to its address
             * exactly like the bare-name case above; the cast prefix is
             * consumed first (sqlite3.c aSyscall[]: (sqlite3_syscall_ptr)getcwd).
             * Without this branch the element fell into the scalar-constant
             * path, which silently stored 0 - every aSyscall pCurrent was
             * NULL and the first VFS syscall jumped to 0. */
            while (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                c->lex.token_pos++;
                (void)zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
                while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STAR) c->lex.token_pos++;
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
            }
            char fnm[128];
            snprintf(fnm, sizeof(fnm), "%s", c->lex.tokens[c->lex.token_pos].str_val);
            ZeroCCFunction *rfn = zero_cc_find_function(c, fnm);
            c->lex.token_pos++;
            if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                ZeroCCDataReloc dr = {0};
                dr.data_patch_offset = data_patch_off + tgt.abs_off;
                dr.target_kind = (rfn && rfn->is_object) ? 2 : 3;
                dr.target_global_idx = -1;
                snprintf(dr.target_extern_name, sizeof(dr.target_extern_name), "%s", fnm);
                zc_record_static_init_reloc(c, &dr);
            }
            zc_init_cursor_leaf(cursor, has_desig, &tgt);
        } else if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN &&
                   zc_probe_paren_str_elem(c, c->lex.token_pos,
                                           &paren_str_idx, &paren_str_end) &&
                   (tgt.val_type.tag == TYPE_PTR || tgt.arr_ctx_size > 0)) {
            /* Parenthesized string literal element (OSSL_PARAM_DEFN):
             * same emission as the plain string element. */
            const ZeroCCToken *str_t = &c->lex.tokens[paren_str_idx];
            if (tgt.arr_ctx_size > 0) {
                const char *sv = str_t->allocated_str ? str_t->allocated_str
                                                      : str_t->str_val;
                size_t sl = zero_cc_token_str_len(str_t);
                size_t term_sz = zc_token_string_width(str_t);
                size_t off_in_ctx = (tgt.abs_off >= tgt.arr_ctx_off)
                    ? (tgt.abs_off - tgt.arr_ctx_off) : 0;
                size_t cap = (off_in_ctx < tgt.arr_ctx_size)
                    ? (tgt.arr_ctx_size - off_in_ctx) : 0;
                size_t copy = (sl + term_sz <= cap) ? (sl + term_sz) : cap;
                for (size_t bi = 0; bi < copy; bi++) {
                    if (tgt.abs_off + bi < buf_cap)
                        buf[tgt.abs_off + bi] = (bi < sl) ? (uint8_t)sv[bi] : 0;
                }
                if (cursor) {
                    size_t str_adv = tgt.is_scalar
                        ? (tgt.in_member ? (tgt.arr_ctx_size / term_sz)
                                         : (copy / term_sz))
                        : tgt.advance;
                    zc_init_advance_cursor(cursor, has_desig, &tgt, str_adv);
                }
            } else {
                ZcInitStringAddr string = zc_init_string_addr(c, paren_str_idx, false);
                zc_record_init_string_addr(c, &string, data_patch_off + tgt.abs_off,
                                           ZC_INIT_STRING_KEEP_LITERAL);
                zc_init_cursor_leaf(cursor, has_desig, &tgt);
            }
            c->lex.token_pos = paren_str_end;
        } else if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN &&
                   zc_probe_cast_str_elem(c, c->lex.token_pos, &cast_str_close)) {
            /* Cast of a string literal to a pointer in a static aggregate
             * initializer: `static unsigned char * const a[] = { (u8 *)" " };
             * (sqlite3.c concatFunc). Same emission as the plain string
             * element - rodata copy + data reloc for the pointer slot. */
            ZcInitStringAddr string = zc_init_string_addr(c, cast_str_close + 1, false);
            c->lex.token_pos = string.end;
            zc_record_init_string_addr(c, &string, data_patch_off + tgt.abs_off,
                                       ZC_INIT_STRING_KEEP_LITERAL);
            zc_init_cursor_leaf(cursor, has_desig, &tgt);
        } else {
            /* Scalar constant value (int/char/float/enum/sizeof). */
            bool is_f = (c->lex.tokens[c->lex.token_pos].type == TK_FLOAT ||
                         (tgt.val_type.tag == TYPE_FLOAT || tgt.val_type.tag == TYPE_DOUBLE) ||
                         (tgt.val_type.is_half && tgt.val_type.size == 2) ||
                         (tgt.val_type.is_bf16 && tgt.val_type.size == 2));
            /* Elided braces: a scalar into an aggregate target fills the
             * first leaf of that aggregate (C99 6.7.9p14). */
            size_t off = tgt.abs_off;
            size_t w = tgt.is_scalar ? tgt.scalar_sz : 0;
            size_t wfull = w; /* pre-clamp object width (16 for long double) */
            bool is_bf = tgt.is_bitfield;
            uint8_t boff = tgt.bit_offset;
            uint8_t bw = tgt.bit_width;
            bool bf_sso = false; /* bit-field unit stored big-endian (SSO) */
            bool leaf_is_bool = tgt.is_scalar && tgt.val_type.tag == TYPE_BOOL;
            bool leaf_is_float = tgt.is_scalar && (tgt.val_type.tag == TYPE_FLOAT || tgt.val_type.tag == TYPE_DOUBLE || tgt.val_type.is_half || tgt.val_type.is_bf16 || tgt.val_type.is_complex);
            if (!tgt.is_scalar) {
                size_t loff = 0, lsz = 0;
                uint8_t lsso_unit = 0;
                zc_object_resolve_scalar_leaf_bf(&tgt.val_type, tgt.local_leaf, &loff, &lsz,
                                                 &is_bf, &boff, &bw, &leaf_is_float,
                                                 &bf_sso, &lsso_unit, &leaf_is_bool);
                off += loff;
                w = lsz ? lsz : 4;
                wfull = w;
                if (cursor) {
                    size_t cnt = is_range ? (size_t)(desig_hi - desig_lo + 1) : 1;
                    zc_init_advance_cursor(cursor, has_desig, &tgt, has_desig ? cnt : 1);
                }
            } else {
                if (w > 8) w = 8;
                if (w == 0) w = 4;
                if (cursor) {
                    size_t cnt = is_range ? (size_t)(desig_hi - desig_lo + 1) : 1;
                    zc_init_advance_cursor(cursor, has_desig, &tgt, has_desig ? cnt : tgt.advance);
                }
            }
            /* Sprint 450: a packed field can cross its declared
             * type's boundary; the read-modify-write width must cover
             * boff + bw or the field's top bits are dropped. */
            if (is_bf) {
                size_t need = ((size_t)boff + bw + 7) / 8;
                while (w < need && w < 8) w *= 2;
            }
            size_t wv = (w < 8) ? w : 8; /* value width actually written */
            /* Leaf conversion: _Bool value != 0 (0.5/NAN/2 -> 1, bit-fields
             * included), integer leaves truncate FP constants. */
            bool conv_ready = leaf_is_bool || (is_f && !leaf_is_float); int64_t conv_iv = 0;
            if (conv_ready) { ZCConstVal cv = zero_cc_eval_const_expr_val(c);
                conv_iv = leaf_is_bool ? (zc_cv_is_true(cv) ? 1 : 0) : cv.i; is_f = false; }
            uint64_t exact_lo, exact_hi;
            if (tgt.is_scalar && !is_bf && zc_ext80_narrow_const(c, &tgt.val_type, &exact_lo, &exact_hi)) {
                size_t width = tgt.val_type.size;
                for (int64_t k = 0; k <= (is_range ? (desig_hi - desig_lo) : 0); k++) {
                    size_t eo = off + (size_t)k * step;
                    if (width == 16) zc_write_ext80(buf, eo, buf_cap, exact_lo, exact_hi);
                    else for (size_t i = 0; i < width && eo + i < buf_cap; i++)
                        buf[eo + i] = (uint8_t)(exact_lo >> (8 * i));
                }
            } else if (is_f && tgt.val_type.dec_width && c->tgt.isa == ISA_X86_64 && tgt.is_scalar) {
                /* C23 decimal leaf: the full BID pattern from the
                 * typed decimal constant folder (literals and
                 * arithmetic alike); shapes the folder rejects fall
                 * back to the evaluated double value, converted
                 * exactly. */
                int dw = tgt.val_type.dec_width;
                uint64_t dlo = 0, dhi = 0;
                int dr = zc_dec_const_bits(c, dw, &dlo, &dhi);
                if (!dr) {
                    double dvq = zero_cc_eval_const_expr_float(c);
                    zc_dec_bits_from_double(dw, dvq, &dlo, &dhi);
                }
                size_t nb = dw == 32 ? 4 : dw == 64 ? 8 : 16;
                for (int64_t k = 0; k <= (is_range ? (desig_hi - desig_lo) : 0); k++) {
                    size_t eo = off + (size_t)k * step;
                    for (size_t i = 0; i < nb && eo + i < buf_cap; i++) {
                        uint64_t w64 = i < 8 ? dlo : dhi;
                        buf[eo + i] = (uint8_t)(w64 >> (8 * (i & 7)));
                    }
                }
            } else if (zc_init_target_is_ext80(c, &tgt)) {
                uint64_t sig = 0, se = 0;
                if (!zc_ext80_const_bits(c, &sig, &se)) {
                    diag_report_error_at_token(c, "cannot fold extended-precision initializer");
                    (void)zero_cc_eval_const_expr_float(c);
                }
                for (int64_t k = 0; k <= (is_range ? (desig_hi - desig_lo) : 0); k++)
                    zc_write_ext80(buf, off + (size_t)k * step, buf_cap, sig, se);
            } else if (is_f && zc_zt_is_quad(c, &tgt.val_type) && tgt.is_scalar) {
                /* __float128 leaf (quad model): the full 16-byte
                 * binary128 pattern from the typed constant folder
                 * (literals and arithmetic alike); shapes the folder
                 * rejects fall back to the evaluated double value,
                 * extended exactly. */
                uint64_t qlo = 0, qhi = 0;
                int qr = zc_quad_const_bits(c, &qlo, &qhi);
                if (!qr) {
                    double dvq = zero_cc_eval_const_expr_float(c);
                    zc_quad_from_double(dvq, &qlo, &qhi);
                }
                for (int64_t k = 0; k <= (is_range ? (desig_hi - desig_lo) : 0); k++) {
                    size_t eo = off + (size_t)k * step;
                    for (size_t i = 0; i < 8 && eo + i < buf_cap; i++) {
                        buf[eo + i] = (uint8_t)(qlo >> (8 * i));
                    }
                    for (size_t i = 0; i < 8 && eo + 8 + i < buf_cap; i++) {
                        buf[eo + 8 + i] = (uint8_t)(qhi >> (8 * i));
                    }
                }
            } else if (is_f) {
                double dv = zero_cc_eval_const_expr_float(c);
                uint64_t bits = 0;
                if (tgt.val_type.is_half && tgt.is_scalar && w == 2) {
                    bits = zero_cc_double_to_half_bits(dv);
                } else if (tgt.val_type.is_bf16 && tgt.is_scalar && w == 2) {
                    bits = zero_cc_double_to_bf16_bits(dv);
                } else if (w <= 4) {
                    float fv = (float)dv;
                    memcpy(&bits, &fv, sizeof(fv));
                } else {
                    memcpy(&bits, &dv, sizeof(dv));
                }
                for (int64_t k = 0; k <= (is_range ? (desig_hi - desig_lo) : 0); k++) {
                    size_t eo = off + (size_t)k * step;
                    for (size_t i = 0; i < wv && eo + i < buf_cap; i++) {
                        buf[eo + i] = (uint8_t)(bits >> (8 * i));
                    }
                    /* A long double member is 16 bytes but the value is an
                     * 8-byte double - zero the top half so full-size
                     * memcmps see clean storage (c-torture ieee/copysign*). */
                    for (size_t i = wv; i < wfull && eo + i < buf_cap; i++) {
                        buf[eo + i] = 0;
                    }
                }
            } else {
                /* GNU __int128 scalar: extend the 64-bit constant to the
                 * high half (sign for __int128, zero for __uint128_t).
                 * wfull is the full object width (16) with w clamped to 8.
                 * Long double (also 16 bytes) must keep its zero high half. */
                bool is128 = (tgt.val_type.tag == TYPE_INT128 ||
                              tgt.val_type.tag == TYPE_UINT128);
                bool u128 = (tgt.val_type.tag == TYPE_UINT128);
                int64_t iv;
                uint64_t hi_bits = 0;
                if (conv_ready) { iv = conv_iv; hi_bits = (u128 || iv >= 0) ? 0 : ~0ULL;
                } else if (is128 && !is_bf) {
                    /* A 128-bit constant expression (cast, shift, ...)
                     * supplies the high half directly - the int64
                     * evaluator folds `(x << 64)` away, so brace
                     * elements like ((u128)3 << 64) | 2 lost their high
                     * half here (scalars take the _val path in
                     * compile_unit.c and were always correct). */
                    ZCConstVal cv = zero_cc_eval_const_expr_val(c);
                    iv = cv.i;
                    hi_bits = cv.w128 ? cv.hi
                                      : ((u128 || iv >= 0) ? 0 : ~0ULL);
                } else {
                    iv = zero_cc_eval_const_expr(c);
                    hi_bits = (u128 || iv >= 0) ? 0 : ~0ULL;
                }
                for (int64_t k = 0; k <= (is_range ? (desig_hi - desig_lo) : 0); k++) {
                    size_t eo = off + (size_t)k * step;
                    if (is_bf && (int)boff + bw > 64 && bw <= 64 && !bf_sso) {
                        /* Sprint 450: packed straddle across the
                         * 64-bit boundary - write the field's bits
                         * byte by byte; a 64-bit cur word drops the
                         * top bits. */
                        uint64_t vmask = (bw >= 64) ? ~0ULL : ((1ULL << bw) - 1);
                        uint64_t bits = ((uint64_t)iv) & vmask;
                        for (int b = 0; b < bw; b++) {
                            size_t byte_i = eo + (boff + b) / 8;
                            if (byte_i >= buf_cap) break;
                            unsigned bit = 1u << ((boff + b) % 8);
                            if ((bits >> b) & 1ULL) buf[byte_i] |= (uint8_t)bit;
                            else buf[byte_i] &= (uint8_t)~bit;
                        }
                    } else if (is_bf) {
                        uint64_t cur = 0;
                        for (size_t i = 0; i < w && i < 8 && eo + i < buf_cap; i++) {
                            cur |= ((uint64_t)buf[eo + i]) << (8 * i);
                        }
                        uint64_t vmask = (bw >= 64) ? ~0ULL : ((1ULL << bw) - 1);
                        uint64_t fmask = (bw >= 64) ? ~0ULL : (vmask << boff);
                        cur = (cur & ~fmask) | ((((uint64_t)iv) & vmask) << boff);
                        /* scalar_storage_order("big-endian"): the unit's
                         * bytes are stored big-endian - write byte i of
                         * the value-domain word to unit position w-1-i. */
                        size_t uw = (w < 8) ? w : 8;
                        for (size_t i = 0; i < uw && eo + i < buf_cap; i++) {
                            size_t j = bf_sso ? (uw - 1 - i) : i;
                            buf[eo + i] = (uint8_t)((cur >> (8 * j)) & 0xFF);
                        }
                    } else {
                        for (size_t i = 0; i < w && i < 8 && eo + i < buf_cap; i++) {
                            buf[eo + i] = (uint8_t)((uint64_t)iv >> (8 * i));
                        }
                        /* scalar_sz (hence wfull) is clamped to 8 at
                         * target resolution, so a direct __int128 leaf
                         * (array element, scalar member) reports wfull 8;
                         * the type's own size is the full object width. */
                        size_t wfull128 = (tgt.val_type.size > wfull)
                                              ? tgt.val_type.size : wfull;
                        if (is128 && wfull128 == 16) {
                            for (size_t i = 8; i < wfull128 && eo + i < buf_cap; i++) {
                                buf[eo + i] = (uint8_t)(hi_bits >> (8 * (i - 8)));
                            }
                        }
                    }
                }
            }
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
            c->lex.token_pos++;
        } else if (c->lex.token_pos == iter_start ||
                   (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACE)) {
            diag_report_error_at_token(c, "unexpected token in brace initializer");
            int depth = 0;
            while (c->lex.token_pos < c->lex.token_count) {
                if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) depth++;
                else if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) {
                    if (depth == 0) break;
                    depth--;
                }
                c->lex.token_pos++;
            }
            break;
        }
    }
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) c->lex.token_pos++;
}

bool zero_cc_static_local_register(ZeroCCCompiler *c, ZeroCCSym *sym) {
    ZeroCCType t = sym->type;
    size_t size = t.size ? t.size : 8;
    size_t alloc = (size + 7) & ~(size_t)7;   /* mirror storage is rounded to eight bytes */
    size_t align = t.align > 8 ? (size_t)t.align : 8;
    while (c->out.data_section.length % align) zero_cc_emit_u8(&c->out.data_section, 0);
    size_t off = c->out.data_section.length;
    for (size_t i = 0; i < alloc; i++) zero_cc_emit_u8(&c->out.data_section, 0);
    char mangled[48];
    if (c->tu_index > 0) {
        snprintf(mangled, sizeof(mangled), "__sl_%d_%zu", c->tu_index, c->loc.static_seq++);
    } else {
        snprintf(mangled, sizeof(mangled), "__sl_%zu", c->loc.static_seq++);
    }
    bool has_init = (c->lex.token_pos < c->lex.token_count &&
                     c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN);
    if (add_global_var(c, mangled, t, off, alloc, true, has_init) < 0) {
        diag_report_error_at_token(c, "out of memory registering static local '%s'", sym->name);
        return false;
    }
    sym->is_static_local = true;
    sym->static_data_offset = off;
    snprintf(sym->static_global_name, sizeof(sym->static_global_name), "%s", mangled);
    return true;
}

/* Probe a whole record compound value, optionally in grouping parentheses.
 * Keep suffixes, casts and address-taking on their existing expression paths. */
static bool zc_probe_record_compound_value(ZeroCCCompiler *c, ZeroCCType *type,
                                            size_t *brace, size_t *end) {
    size_t p = c->lex.token_pos;
    size_t limit = c->lex.token_count;
    size_t wrapped = 0;
    while (p + 1 < limit && c->lex.tokens[p].type == TK_LPAREN &&
           c->lex.tokens[p + 1].type == TK_LPAREN) {
        p++;
        wrapped++;
    }
    if (p + 1 >= limit || c->lex.tokens[p].type != TK_LPAREN ||
        !zero_cc_tok_is_type_start(c, p + 1)) return false;
    size_t q = p + 1;
    *type = zero_cc_parse_type_name_at_pos(c, &q);
    if (q + 1 >= limit || c->lex.tokens[q].type != TK_RPAREN ||
        c->lex.tokens[q + 1].type != TK_LBRACE) return false;
    *brace = ++q;
    size_t depth = 1;
    for (++q; q < limit && depth; q++) {
        if (c->lex.tokens[q].type == TK_LBRACE) depth++;
        if (c->lex.tokens[q].type == TK_RBRACE) depth--;
    }
    if (depth) return false;
    for (size_t i = 0; i < wrapped; i++, q++) {
        if (q >= limit || c->lex.tokens[q].type != TK_RPAREN) return false;
    }
    if (q >= limit || (c->lex.tokens[q].type != TK_SEMI &&
                       c->lex.tokens[q].type != TK_COMMA)) return false;
    *end = q;
    return true;
}

static bool zc_static_local_write_init(ZeroCCCompiler *c, ZeroCCSym *sym) {
    if (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) {
        ZeroCCType type;
        size_t brace, end;
        if (zc_probe_record_compound_value(c, &type, &brace, &end)) {
            if (type.tag != sym->type.tag || type.size != sym->type.size ||
                type.members != sym->type.members ||
                strcmp(type.struct_name, sym->type.struct_name) != 0) return false;
            size_t off = sym->static_data_offset;
            size_t size = sym->type.size;
            size_t cap = c->out.data_section.length;
            if (off > cap || size > cap - off) return false;
            /* The brace emitter may grow .data while allocating an anonymous
             * object. Stage bytes off-buffer but record relocations at their
             * real destination; there is no separate object to relocate. */
            uint8_t *bytes = calloc(size ? size : 1, 1);
            if (!bytes) return false;
            size_t cursor = 0;
            c->lex.token_pos = brace;
            zc_emit_brace_init_static(c, type, bytes, 0, size, off, &cursor, 0, true);
            memcpy(c->out.data_section.data + off, bytes, size);
            free(bytes);
            c->lex.token_pos = end;
            return true;
        }
    }

    uint64_t exact_lo, exact_hi;
    if (zc_ext80_narrow_const(c, &sym->type, &exact_lo, &exact_hi)) {
        size_t off = sym->static_data_offset, cap = c->out.data_section.length;
        uint8_t *buf = (uint8_t *)c->out.data_section.data;
        if (sym->type.size == 16) zc_write_ext80(buf, off, cap, exact_lo, exact_hi);
        else for (size_t i = 0; i < sym->type.size && off + i < cap; i++)
            buf[off + i] = (uint8_t)(exact_lo >> (8 * i));
        return true;
    }
    if (zc_zt_is_ext80(c, &sym->type)) {
        size_t start = c->lex.token_pos;
        size_t braces = 0;
        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
            braces++;
            c->lex.token_pos++;
        }
        uint64_t sig = 0, se = 0;
        bool empty = braces && c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACE;
        if (!empty && !zc_ext80_const_bits(c, &sig, &se)) { c->lex.token_pos = start; return false; }
        while (braces) {
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA)
                c->lex.token_pos++;
            if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) {
                c->lex.token_pos = start;
                return false;
            }
            braces--;
            c->lex.token_pos++;
        }
        zc_write_ext80((uint8_t *)c->out.data_section.data, sym->static_data_offset, c->out.data_section.length, sig, se);
        return true;
    }
    if (sym->type.is_complex) {
        size_t off = sym->static_data_offset;
        if (off > c->out.data_section.length || sym->type.size > c->out.data_section.length - off) return false;
        return zc_encode_complex_init(c, &sym->type,
                                     (uint8_t *)c->out.data_section.data + off,
                                     c->out.data_section.length - off);
    }
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACE &&
        (sym->type.tag == TYPE_ARRAY || sym->type.tag == TYPE_STRUCT ||
         sym->type.tag == TYPE_UNION)) {
        /* Sprint 781: address elements (&a[1], &head.first) go through
         * the brace emitter too; the old zc_static_array_has_addr_elem
         * exclusion fell back to the scalar path, which only handled
         * a single element and left multi-element address arrays
         * zeroed. */
        size_t total = (sym->type.size > 0) ? sym->type.size : 8;
        if (sym->static_data_offset + total > c->out.data_section.length) return false;
        size_t cursor = 0;
        zc_emit_brace_init_static(c, sym->type, (uint8_t *)c->out.data_section.data,
                                  sym->static_data_offset, c->out.data_section.length,
                                  0, &cursor, 0, sym->type.tag != TYPE_ARRAY);
        return true;
    }
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACE &&
        sym->type.tag != TYPE_ARRAY && sym->type.tag != TYPE_STRUCT &&
        sym->type.tag != TYPE_UNION) {
        c->lex.token_pos++; /* consume '{' */
        /* Sprint 973: a float/double brace initializer (incl. a
         * static compound literal) stores IEEE bits, not the integer
         * constant's bits (`(static double){102}` read as 0). */
        bool fp_scalar = (sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE) &&
                         !sym->type.is_complex && !sym->type.is_half && !sym->type.is_bf16;
        ZCConstVal cv = {0};
        int64_t val = 0;
        if (fp_scalar || sym->type.tag == TYPE_BOOL) cv = zero_cc_eval_const_expr_val(c);
        else val = zero_cc_eval_const_expr(c);
        if (sym->type.tag == TYPE_BOOL) val = zc_cv_is_true(cv) ? 1 : 0;
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) {
            c->lex.token_pos++;
        }
        size_t sz = sym->type.size ? sym->type.size : 4;
        uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
        if (fp_scalar) {
            double dv = (cv.kind == ZC_CV_FLOAT || cv.kind == ZC_CV_COMPLEX)
                            ? cv.r
                            : (!cv.signed_ && cv.i < 0 ? (double)(uint64_t)cv.i
                                                        : (double)cv.i);
            if (sz == 4) { float fv = (float)dv; memcpy(dst, &fv, 4); }
            else memcpy(dst, &dv, 8);
        } else {
            memcpy(dst, &val, sz <= 8 ? sz : 8);
        }
        return true;
    }
    if (c->lex.token_pos + 1 < c->lex.token_count &&
        c->lex.tokens[c->lex.token_pos].type == TK_LBRACE &&
        c->lex.tokens[c->lex.token_pos + 1].type == TK_RBRACE) {
        c->lex.token_pos += 2;
        size_t total = (sym->type.size > 0) ? sym->type.size : 8;
        size_t cap_end = sym->static_data_offset + total;
        if (c->out.data_section.length < cap_end) {
            size_t grow = cap_end - c->out.data_section.length;
            zero_cc_buf_ensure(&c->out.data_section, grow);
            memset(c->out.data_section.data + c->out.data_section.length, 0, grow);
            c->out.data_section.length = cap_end;
        }
        uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
        memset(dst, 0, total);
        return true;
    }
    bool is_float = (sym->type.tag == TYPE_FLOAT || sym->type.tag == TYPE_DOUBLE ||
                     (sym->type.is_half && sym->type.size == 2) ||
                     (sym->type.is_bf16 && sym->type.size == 2));
    if (sym->type.tag != TYPE_BOOL && c->lex.token_pos < c->lex.token_count &&
        (c->lex.tokens[c->lex.token_pos].type == TK_MINUS || c->lex.tokens[c->lex.token_pos].type == TK_PLUS)) {
        bool neg = (c->lex.tokens[c->lex.token_pos].type == TK_MINUS);
        c->lex.token_pos++;
        if (c->lex.token_pos >= c->lex.token_count) return false;
        ZeroCCTokType t2 = c->lex.tokens[c->lex.token_pos].type;
        if (is_float) {
            if (t2 != TK_FLOAT && t2 != TK_NUM) return false;
            if (sym->type.dec_width && c->tgt.isa == ISA_X86_64) {
                /* C23 decimal static local: a plain signed decimal
                 * literal takes its BID pattern here (the sign was
                 * consumed above and arrives as `neg`); anything
                 * else (integer literal, arithmetic) goes to the
                 * decimal constant folder, re-entering at the sign
                 * token. */
                int dw = sym->type.dec_width;
                ZeroCCTokType after_lit = (c->lex.token_pos + 1 < c->lex.token_count)
                    ? c->lex.tokens[c->lex.token_pos + 1].type : TK_EOF;
                const ZeroCCToken *lt = &c->lex.tokens[c->lex.token_pos];
                uint64_t dlo = 0, dhi = 0;
                if (lt->type == TK_FLOAT && lt->dec_width == dw &&
                    after_lit != TK_PLUS && after_lit != TK_MINUS &&
                    after_lit != TK_STAR && after_lit != TK_SLASH &&
                    after_lit != TK_PERCENT) {
                    dlo = lt->dec_lo;
                    dhi = lt->dec_hi;
                    c->lex.token_pos++;
                    if (neg) {
                        if (dw == 32) dlo ^= 1ULL << 31;
                        else if (dw == 64) dlo ^= 1ULL << 63;
                        else dhi ^= 1ULL << 63;
                    }
                } else {
                    size_t expr_start = c->lex.token_pos - 1; /* the sign token */
                    c->lex.token_pos = expr_start;
                    if (!zc_dec_const_bits(c, dw, &dlo, &dhi)) {
                        c->lex.token_pos = expr_start;
                        return false;
                    }
                }
                uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
                size_t nb = dw == 32 ? 4 : dw == 64 ? 8 : 16;
                for (size_t i = 0; i < nb; i++) {
                    uint64_t w64 = i < 8 ? dlo : dhi;
                    dst[i] = (uint8_t)(w64 >> (8 * (i & 7)));
                }
                return true;
            }
            if (zc_zt_is_quad(c, &sym->type)) {
                /* __float128 static local (quad model): a plain signed
                 * literal takes its exact binary128 pattern here (the
                 * sign was consumed above and arrives as `neg`); an
                 * arithmetic expression goes to the constant folder,
                 * re-entering at the sign token. */
                ZeroCCTokType after_lit = (c->lex.token_pos + 1 < c->lex.token_count)
                    ? c->lex.tokens[c->lex.token_pos + 1].type : TK_EOF;
                const ZeroCCToken *lt = &c->lex.tokens[c->lex.token_pos];
                int unsigned_lit = (lt->type == TK_NUM) &&
                    ((lt->int_suffix & 1) || (lt->num_val < 0 && !(lt->int_suffix & 6)));
                uint64_t qlo = 0, qhi = 0;
                if (unsigned_lit ||
                    after_lit == TK_PLUS || after_lit == TK_MINUS ||
                    after_lit == TK_STAR || after_lit == TK_SLASH ||
                    after_lit == TK_PERCENT) {
                    size_t expr_start = c->lex.token_pos - 1; /* the sign token */
                    c->lex.token_pos = expr_start;
                    if (!zc_quad_const_bits(c, &qlo, &qhi)) {
                        c->lex.token_pos = expr_start;
                        return false;
                    }
                } else {
                    if (!zc_quad_bits_from_token(&c->lex.tokens[c->lex.token_pos], &qlo, &qhi)) return false;
                    c->lex.token_pos++;
                    if (neg) qhi ^= 1ULL << 63;
                }
                uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
                for (size_t i = 0; i < 8; i++) dst[i] = (uint8_t)(qlo >> (8 * i));
                for (size_t i = 0; i < 8; i++) dst[8 + i] = (uint8_t)(qhi >> (8 * i));
                return true;
            }
            double dv = is_float && t2 == TK_FLOAT ?
                (double)c->lex.tokens[c->lex.token_pos].float_val : (double)c->lex.tokens[c->lex.token_pos].num_val;
            c->lex.token_pos++;
            if (neg) dv = -dv;
            uint64_t bits;
            size_t width;
            if (sym->type.is_half && sym->type.size == 2) {
                bits = zero_cc_double_to_half_bits(dv);
                width = 2;
            } else if (sym->type.is_bf16 && sym->type.size == 2) {
                bits = zero_cc_double_to_bf16_bits(dv);
                width = 2;
            } else if (sym->type.tag == TYPE_FLOAT) {
                float fv = (float)dv;
                bits = 0;
                memcpy(&bits, &fv, sizeof(fv));
                width = 4;
            } else {
                memcpy(&bits, &dv, sizeof(bits));
                width = 8;
            }
            uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
            for (size_t i = 0; i < width; i++) dst[i] = (uint8_t)(bits >> (8 * i));
            return true;
        } else {
            if (t2 != TK_NUM && t2 != TK_CHAR_LIT) return false;
            int64_t iv = (int64_t)c->lex.tokens[c->lex.token_pos].num_val;
            c->lex.token_pos++;
            if (neg) iv = -iv;
            uint64_t bits = (uint64_t)iv;
            size_t width = (sym->type.size >= 8) ? 8 : ((size_t)sym->type.size > 0 ? (size_t)sym->type.size : 8);
            uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
            for (size_t i = 0; i < width; i++) dst[i] = (uint8_t)(bits >> (8 * i));
            return true;
        }
    }
    if (c->lex.token_pos >= c->lex.token_count) return false;
    ZeroCCTokType t = c->lex.tokens[c->lex.token_pos].type;
    if (t == TK_STRING && sym->type.tag == TYPE_ARRAY && sym->type.base &&
        ((sym->type.base->tag == TYPE_INT8 || sym->type.base->tag == TYPE_UINT8) ||
         zc_matches_string_units(sym->type.base->tag, zc_token_string_width(&c->lex.tokens[c->lex.token_pos])))) {
        size_t term_sz = zc_token_string_width(&c->lex.tokens[c->lex.token_pos]);
        c->lex.token_pos++;
        const char *s = c->lex.tokens[c->lex.token_pos - 1].allocated_str ? c->lex.tokens[c->lex.token_pos - 1].allocated_str : c->lex.tokens[c->lex.token_pos - 1].str_val;
        size_t len = zero_cc_token_str_len(&c->lex.tokens[c->lex.token_pos - 1]) + term_sz;
        size_t esz = (sym->type.base->size > 0) ? sym->type.base->size : 1;
        size_t capacity = (sym->type.array_len > 0) ? sym->type.array_len * esz : len;
        if (len - (term_sz == 2 ? term_sz : 0) > capacity) {
            diag_report_warning_at_token(c,
                "initializer-string for array of %s is too long",
                term_sz == 2 ? "char16_t" : term_sz == 4 ? "wchar_t" : (sym->type.base->tag == TYPE_UINT8 ? "unsigned char" : "char"));
        }
        size_t copy_len = (len < capacity) ? len : capacity;
        size_t max_write = sym->static_data_offset + copy_len;
        if (c->out.data_section.length < max_write) {
            zero_cc_buf_ensure(&c->out.data_section, max_write - c->out.data_section.length);
        }
        uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
        memset(dst, 0, capacity);
        memcpy(dst, s, copy_len);
        if (sym->type.array_len == 0) {
            sym->type.array_len = esz > 0 ? (len / esz) : len;
            sym->type.size = len;
        }
        size_t written_end = sym->static_data_offset + capacity;
        if (c->out.data_section.length < written_end) {
            c->out.data_section.length = written_end;
        }
        return true;
    }
    if (t == TK_LBRACE && sym->type.tag == TYPE_ARRAY) {
        c->lex.token_pos++; /* { */
        ZeroCCType *eb = sym->type.base;
        size_t elem_sz = (eb && eb->size > 0) ? eb->size : 1;
        bool elem_is_ptr  = (eb && eb->tag == TYPE_PTR);
        size_t total = (sym->type.size > 0) ? sym->type.size : 0;
        size_t off = 0;
        size_t reserve = total > 0 ? total : elem_sz * 64;
        size_t cap_end = sym->static_data_offset + reserve;
        if (c->out.data_section.length < cap_end) {
            size_t grow = cap_end - c->out.data_section.length;
            zero_cc_buf_ensure(&c->out.data_section, grow);
            memset(c->out.data_section.data + c->out.data_section.length, 0, grow);
        }
        uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) {
            if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
                c->lex.token_pos++;
                continue;
            }
            if (c->lex.tokens[c->lex.token_pos].type == TK_STRING) {
                ZcInitStringAddr string = zc_init_string_addr(c, c->lex.token_pos, false);
                const ZeroCCToken *tok = string.literal;
                size_t width = string.unit;
                const char *sv = tok->allocated_str ? tok->allocated_str : tok->str_val;
                size_t slen = zero_cc_token_str_len(tok) + width;
                size_t addend = 0;
                zc_addr_const_offset(c, &string.end, width, &addend);
                string.addend = (int64_t)addend;
                c->lex.token_pos = string.end;
                if (elem_is_ptr) {
                    zc_record_init_string_addr(c, &string, sym->static_data_offset + off,
                                               ZC_INIT_STRING_KEEP_LITERAL);
                    off += 8;
                } else if (eb && zc_matches_string_units(eb->tag, width)) {
                    if (total > 0 && off + slen > total) slen = (total > off) ? (total - off) : 0;
                    memcpy(dst + off, sv, slen);
                    off += slen;
                } else {
                    return false;
                }
                if (c->lex.token_pos < c->lex.token_count &&
                    c->lex.tokens[c->lex.token_pos].type == TK_COMMA) c->lex.token_pos++;
                continue;
            }
            if (c->lex.tokens[c->lex.token_pos].type == TK_AMP &&
                c->lex.token_pos + 1 < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos + 1].type == TK_IDENT) {
                size_t apos = c->lex.token_pos;
                c->lex.token_pos++;
                char anm[128];
                snprintf(anm, sizeof(anm), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                c->lex.token_pos++;
                ZeroCCGlobalVar *agv = find_global_var(c, anm);
                if (agv) {
                    size_t moff = 0;
                    ZeroCCType cur = agv->type;
                    bool chain_ok = true;
                    while (c->lex.token_pos < c->lex.token_count &&
                           c->lex.tokens[c->lex.token_pos].type == TK_DOT) {
                        c->lex.token_pos++;
                        if (c->lex.token_pos >= c->lex.token_count ||
                            c->lex.tokens[c->lex.token_pos].type != TK_IDENT) {
                            chain_ok = false; break;
                        }
                        const char *mnm = c->lex.tokens[c->lex.token_pos].str_val;
                        c->lex.token_pos++;
                        if (cur.tag != TYPE_STRUCT && cur.tag != TYPE_UNION) {
                            chain_ok = false; break;
                        }
                        bool mfound = false;
                        for (size_t mi = 0; mi < cur.member_count; mi++) {
                            ZeroCCStructMember *mm = &cur.members[mi];
                            if (strcmp(mm->name, mnm) == 0) {
                                moff += mm->offset;
                                cur = *mm->base;
                                if (mm->tag == TYPE_ARRAY) {
                                    cur.tag = TYPE_ARRAY;
                                    cur.base = mm->base;
                                    cur.array_len = 0;
                                }
                                mfound = true;
                                break;
                            }
                        }
                        if (!mfound) { chain_ok = false; break; }
                    }
                    while (chain_ok && c->lex.token_pos < c->lex.token_count &&
                           c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                        c->lex.token_pos++;
                        if (cur.tag != TYPE_ARRAY || !cur.base) {
                            chain_ok = false; break;
                        }
                        size_t dstart = c->lex.token_pos;
                        int64_t aidx = zero_cc_eval_const_expr(c);
                        if (c->lex.token_pos == dstart ||
                            c->lex.token_pos >= c->lex.token_count ||
                            c->lex.tokens[c->lex.token_pos].type != TK_RBRACKET) {
                            chain_ok = false; break;
                        }
                        c->lex.token_pos++;
                        moff += (size_t)aidx * (cur.base->size > 0 ? cur.base->size : 1);
                        cur = *cur.base;
                    }
                    if (chain_ok &&
                        (c->lex.token_pos >= c->lex.token_count ||
                         c->lex.tokens[c->lex.token_pos].type == TK_COMMA ||
                         c->lex.tokens[c->lex.token_pos].type == TK_RBRACE)) {
                        if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                            ZeroCCDataReloc adr = {0};
                            adr.data_patch_offset = sym->static_data_offset + off;
                            adr.target_kind = 1;
                            adr.target_global_idx = (int)(agv - c->syms.global_vars);
                            adr.target_data_offset = moff;
                            zc_record_static_init_reloc(c, &adr);
                        }
                        off += 8;
                        if (c->lex.token_pos < c->lex.token_count &&
                            c->lex.tokens[c->lex.token_pos].type == TK_COMMA) c->lex.token_pos++;
                        continue;
                    }
                } else {
                    ZeroCCFunction *afn = zero_cc_find_function(c, anm);
                    if (afn &&
                        (c->lex.token_pos >= c->lex.token_count ||
                         c->lex.tokens[c->lex.token_pos].type == TK_COMMA ||
                         c->lex.tokens[c->lex.token_pos].type == TK_RBRACE)) {
                        if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                            ZeroCCDataReloc adr = {0};
                            adr.data_patch_offset = sym->static_data_offset + off;
                            adr.target_kind = afn->is_object ? 2 : 3;
                            adr.target_global_idx = -1;
                            snprintf(adr.target_extern_name, sizeof(adr.target_extern_name), "%s", anm);
                            zc_record_static_init_reloc(c, &adr);
                        }
                        off += 8;
                        if (c->lex.token_pos < c->lex.token_count &&
                            c->lex.tokens[c->lex.token_pos].type == TK_COMMA) c->lex.token_pos++;
                        continue;
                    }
                }
                c->lex.token_pos = apos;
            }
            size_t start = c->lex.token_pos;
            int64_t iv = zero_cc_eval_const_expr(c);
            if (c->lex.token_pos == start) return false;
            ZeroCCTokType after = (c->lex.token_pos < c->lex.token_count) ? c->lex.tokens[c->lex.token_pos].type : TK_EOF;
            if (after != TK_COMMA && after != TK_RBRACE) return false;
            uint64_t bits = (uint64_t)iv;
            size_t w = (elem_sz < 8) ? elem_sz : 8;
            if (total > 0 && off + w > total) w = (total > off) ? (total - off) : 0;
            for (size_t i = 0; i < w; i++) dst[off + i] = (uint8_t)(bits >> (8 * i));
            off += w;
            if (c->lex.token_pos < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos].type == TK_COMMA) c->lex.token_pos++;
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) c->lex.token_pos++;
        if (sym->type.array_len == 0 && off > 0) {
            sym->type.array_len = (elem_sz > 0) ? (off / elem_sz) : off;
            if (eb && eb->size > 0) sym->type.size = off;
        }
        size_t written_end = sym->static_data_offset + off;
        if (c->out.data_section.length < written_end) {
            c->out.data_section.length = written_end;
        }
        return true;
    }
    if (t == TK_LBRACE && (sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION)) {
        size_t total = (sym->type.size > 0) ? sym->type.size : 8;
        size_t fam_extra = zc_measure_fam_init_bytes(c, &sym->type);
        if (fam_extra > 0) total += fam_extra;
        size_t cap_end = sym->static_data_offset + total;
        if (c->out.data_section.length < cap_end) {
            size_t grow = cap_end - c->out.data_section.length;
            zero_cc_buf_ensure(&c->out.data_section, grow);
            memset(c->out.data_section.data + c->out.data_section.length, 0, grow);
            c->out.data_section.length = cap_end;
        }
        uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
        memset(dst, 0, total);
        size_t init_cursor = 0;
        zc_emit_brace_init_static(c, sym->type, dst, 0, total,
                                  sym->static_data_offset, &init_cursor, fam_extra, true);
        return true;
    }
    if (sym->type.tag == TYPE_PTR) {
        size_t save = c->lex.token_pos;
        bool ok = false;
        ZcInitAddress shared_addr;
        if (zc_eval_static_init_address(c, ZC_INIT_ADDR_LOCAL_SCALAR, &shared_addr)) {
            if (shared_addr.kind != ZC_INIT_ADDR_INVALID_OFFSET &&
                c->out.data_reloc_count >= ZERO_CC_MAX_DATA_RELOCS) return false;
            size_t cap_end = sym->static_data_offset + 8;
            if (cap_end > c->out.data_section.length) {
                zero_cc_buf_ensure(&c->out.data_section, cap_end - c->out.data_section.length);
                c->out.data_section.length = cap_end;
            }
            zc_commit_static_init_address(c, &shared_addr, sym->static_data_offset);
            memset((uint8_t *)c->out.data_section.data + sym->static_data_offset, 0, 8);
            return true;
        }
        if (zc_wrapped_decay_reads_local(c, save)) return false;
        if (c->lex.token_pos < c->lex.token_count &&
            (c->lex.tokens[c->lex.token_pos].type == TK_NUM ||
             c->lex.tokens[c->lex.token_pos].type == TK_MINUS ||
             c->lex.tokens[c->lex.token_pos].type == TK_PLUS ||
             c->lex.tokens[c->lex.token_pos].type == TK_LPAREN)) {
            size_t start = c->lex.token_pos;
            int64_t pv = zero_cc_eval_const_expr(c);
            if (c->lex.token_pos != start) {
                ZeroCCTokType after = (c->lex.token_pos < c->lex.token_count) ?
                    c->lex.tokens[c->lex.token_pos].type : TK_EOF;
                if (after == TK_SEMI || after == TK_COMMA) {
                    uint64_t bits = (uint64_t)pv;
                    size_t cap_end = sym->static_data_offset + 8;
                    if (c->out.data_section.length < cap_end) {
                        zero_cc_buf_ensure(&c->out.data_section, cap_end - c->out.data_section.length);
                        c->out.data_section.length = cap_end;
                    }
                    uint8_t *pd = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
                    for (size_t i = 0; i < 8; i++) pd[i] = (uint8_t)(bits >> (8 * i));
                    return true;
                }
            }
            c->lex.token_pos = start;
        }
        if (c->lex.token_pos < c->lex.token_count &&
            (c->lex.tokens[c->lex.token_pos].type == TK_AMP ||
             c->lex.tokens[c->lex.token_pos].type == TK_IDENT ||
             c->lex.tokens[c->lex.token_pos].type == TK_STRING)) {
            ZeroCCDataReloc pending = { .data_patch_offset = sym->static_data_offset,
                .target_global_idx = -1 };
            ZcInitStringAddr string = {0};
            ZeroCCDataReloc *dr = c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS
                ? &pending : NULL;
            size_t cap_end = sym->static_data_offset + 8;
            if (c->out.data_section.length < cap_end) {
                zero_cc_buf_ensure(&c->out.data_section, cap_end - c->out.data_section.length);
                c->out.data_section.length = cap_end;
            }
            if (dr) dr->data_patch_offset = sym->static_data_offset;
            if (c->lex.tokens[c->lex.token_pos].type == TK_AMP) {
                c->lex.token_pos++;
                int groups = zc_init_open_lvalue_groups(c, &c->lex.token_pos);
                if (c->lex.token_pos < c->lex.token_count &&
                    c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                    char nm[128];
                    snprintf(nm, sizeof(nm), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                    c->lex.token_pos++;
                    size_t scale = (sym->type.base && sym->type.base->size > 0) ?
                        (size_t)sym->type.base->size : 8;
                    int64_t addend = 0;
                    ZeroCCSym *ls = zc_find_static_local(c, nm);
                    ZeroCCGlobalVar *gv = ls ? NULL : find_global_var(c, nm);
                    if (ls || gv) {
                        ZeroCCType target = ls ? ls->type : gv->type;
                        ZcInitNamedAddr addr;
                        if (zc_init_named_grouped_addr(c, gv, ls, c->lex.token_pos, groups, &addr)) {
                            /* Preserve the scalar declaration's existing outer scale. */
                            while (true) {
                                size_t before = addr.end;
                                zc_addr_const_offset(c, &addr.end, scale, &addr.addend);
                                if (before == addr.end) break;
                            }
                            c->lex.token_pos = addr.end;
                            addend = (int64_t)addr.addend;
                            ok = true;
                        } else if (!groups) {
                            ok = zc_static_ptr_steps(c, target, scale, true, &addend);
                        }
                        if (ok && dr) {
                            addr = (ZcInitNamedAddr){gv, ls, c->lex.token_pos, (size_t)addend, scale};
                            zc_set_named_addr_reloc(c, dr, &addr, false);
                        }
                    } else if (!groups) {
                        ZeroCCFunction *fn = zero_cc_find_function(c, nm);
                        if (fn) {
                            if (dr) {
                                dr->target_kind = fn->is_object ? 2 : 3;
                                snprintf(dr->target_extern_name, sizeof(dr->target_extern_name), "%s", nm);
                            }
                            ok = true;
                        }
                    }
                }
            } else if (c->lex.tokens[c->lex.token_pos].type == TK_STRING) {
                string = zc_init_string_addr(c, c->lex.token_pos, false);
                size_t addend = 0;
                zc_addr_const_offset(c, &string.end, string.unit, &addend);
                string.addend = (int64_t)addend;
                c->lex.token_pos = string.end;
                ok = true;
            } else {
                char nm[128];
                snprintf(nm, sizeof(nm), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                c->lex.token_pos++;
                size_t scale = (sym->type.base && sym->type.base->size > 0) ?
                    (size_t)sym->type.base->size : 8;
                int64_t addend = 0;
                ZeroCCSym *ls = zc_find_static_local(c, nm);
                if (ls && zc_static_ptr_steps(c, ls->type, scale, false, &addend)) {
                    if (dr) zc_static_local_data_reloc(dr, ls, (size_t)addend);
                    ok = true;
                }
                if (!ok) {
                    ZeroCCGlobalVar *gv = ls ? NULL : find_global_var(c, nm);
                    if (gv && zc_static_ptr_steps(c, gv->type, scale, false, &addend)) {
                        if (dr) {
                            dr->target_kind = 1;
                            dr->target_global_idx = (int)(gv - c->syms.global_vars);
                            dr->target_data_offset = gv->data_offset + (size_t)addend;
                        }
                        ok = true;
                    } else if (!gv) {
                        bool ext = false;
                        for (size_t fi = 0; fi < c->syms.function_count; fi++) {
                            if (strcmp(c->syms.functions[fi].name, nm) == 0) { ext = true; break; }
                        }
                        if (ext) {
                            if (dr) {
                                dr->target_kind = 3;
                                snprintf(dr->target_extern_name, sizeof(dr->target_extern_name), "%s", nm);
                            }
                            ok = true;
                        }
                    }
                }
            }
            if (ok && c->lex.token_pos < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos].type != TK_SEMI &&
                c->lex.tokens[c->lex.token_pos].type != TK_COMMA) {
                ok = false; /* unconsumed tail: not a constant form we priced */
            }
            if (ok && dr) {
                if (string.literal) {
                    zc_record_init_string_addr(c, &string, sym->static_data_offset,
                                               ZC_INIT_STRING_FOLD);
                } else {
                    zc_record_static_init_reloc(c, dr);
                }
                uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
                memset(dst, 0, 8);
                return true;
            }
        }
        c->lex.token_pos = save;
        return false;
    }
    if (is_float) {
        size_t start = c->lex.token_pos;
        if (sym->type.dec_width && c->tgt.isa == ISA_X86_64) {
            /* C23 decimal static local: exact BID pattern from the
             * typed decimal constant folder (literals and arithmetic
             * alike); shapes the folder rejects keep the
             * evaluated-double fallback below. */
            int dw = sym->type.dec_width;
            uint64_t dlo = 0, dhi = 0;
            int dr = zc_dec_const_bits(c, dw, &dlo, &dhi);
            if (dr > 0) {
                ZeroCCTokType after = (c->lex.token_pos < c->lex.token_count) ? c->lex.tokens[c->lex.token_pos].type : TK_EOF;
                if (c->lex.token_pos == start || after != TK_SEMI && after != TK_COMMA) { c->lex.token_pos = start; return false; }
                uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
                size_t nb = dw == 32 ? 4 : dw == 64 ? 8 : 16;
                size_t cap_end = sym->static_data_offset + nb;
                if (c->out.data_section.length < cap_end) {
                    zero_cc_buf_ensure(&c->out.data_section, cap_end - c->out.data_section.length);
                    c->out.data_section.length = cap_end;
                }
                for (size_t i = 0; i < nb; i++) {
                    uint64_t w64 = i < 8 ? dlo : dhi;
                    dst[i] = (uint8_t)(w64 >> (8 * (i & 7)));
                }
                return true;
            }
        }
        if (zc_zt_is_quad(c, &sym->type)) {
            /* __float128 static local (quad model): exact binary128
             * pattern from the typed constant folder (literals and
             * arithmetic alike); shapes the folder rejects keep the
             * evaluated-double fallback below. */
            uint64_t qlo = 0, qhi = 0;
            int qr = zc_quad_const_bits(c, &qlo, &qhi);
            if (qr > 0) {
                ZeroCCTokType after = (c->lex.token_pos < c->lex.token_count) ? c->lex.tokens[c->lex.token_pos].type : TK_EOF;
                if (c->lex.token_pos == start || after != TK_SEMI && after != TK_COMMA) { c->lex.token_pos = start; return false; }
                uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
                size_t cap_end = sym->static_data_offset + 16;
                if (c->out.data_section.length < cap_end) {
                    zero_cc_buf_ensure(&c->out.data_section, cap_end - c->out.data_section.length);
                    c->out.data_section.length = cap_end;
                }
                for (size_t i = 0; i < 8; i++) dst[i] = (uint8_t)(qlo >> (8 * i));
                for (size_t i = 0; i < 8; i++) dst[8 + i] = (uint8_t)(qhi >> (8 * i));
                return true;
            }
        }
        double dv = zero_cc_eval_const_expr_float(c);
        if (c->lex.token_pos != start) {
            ZeroCCTokType after = (c->lex.token_pos < c->lex.token_count) ? c->lex.tokens[c->lex.token_pos].type : TK_EOF;
            if (after != TK_SEMI && after != TK_COMMA) { c->lex.token_pos = start; return false; }
            uint64_t bits;
            size_t width;
            if (sym->type.is_half && sym->type.size == 2) {
                bits = zero_cc_double_to_half_bits(dv);
                width = 2;
            } else if (sym->type.is_bf16 && sym->type.size == 2) {
                bits = zero_cc_double_to_bf16_bits(dv);
                width = 2;
            } else if (sym->type.tag == TYPE_FLOAT) {
                float fv = (float)dv;
                bits = 0;
                memcpy(&bits, &fv, sizeof(fv));
                width = 4;
            } else {
                memcpy(&bits, &dv, sizeof(bits));
                width = 8;
            }
            uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
            size_t cap_end = sym->static_data_offset + width;
            if (c->out.data_section.length < cap_end) {
                zero_cc_buf_ensure(&c->out.data_section, cap_end - c->out.data_section.length);
                c->out.data_section.length = cap_end;
            }
            for (size_t i = 0; i < width; i++) dst[i] = (uint8_t)(bits >> (8 * i));
            return true;
        }
        return false;
    }
    if (!is_float) {
        size_t start = c->lex.token_pos;
        int64_t iv = (sym->type.tag == TYPE_BOOL) ? (zc_cv_is_true(zero_cc_eval_const_expr_val(c)) ? 1 : 0) : zero_cc_eval_const_expr(c); /* _Bool: value != 0 */
        if (c->lex.token_pos != start) {
            ZeroCCTokType after = (c->lex.token_pos < c->lex.token_count) ? c->lex.tokens[c->lex.token_pos].type : TK_EOF;
            if (after != TK_SEMI && after != TK_COMMA) return false;
            uint64_t bits = (uint64_t)iv;
            size_t width = (sym->type.size >= 8) ? 8 : ((size_t)sym->type.size > 0 ? (size_t)sym->type.size : 8);
            uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
            for (size_t i = 0; i < width; i++) dst[i] = (uint8_t)(bits >> (8 * i));
            return true;
        }
        return false;
    }
    if (t != TK_NUM && t != TK_CHAR_LIT) return false;
    int64_t iv = (int64_t)c->lex.tokens[c->lex.token_pos].num_val;
    c->lex.token_pos++;
    uint64_t bits = (uint64_t)iv;
    size_t width = (sym->type.size >= 8) ? 8 : ((size_t)sym->type.size > 0 ? (size_t)sym->type.size : 8);
    uint8_t *dst = (uint8_t *)c->out.data_section.data + sym->static_data_offset;
    for (size_t i = 0; i < width; i++) dst[i] = (uint8_t)(bits >> (8 * i));
    return true;
}

/* Mark captures only after the initializer has selected its final arms.
 * The slot is freshly allocated, so overriding its bytes can discard new
 * edges, never old ones. Scan just this initializer's surviving suffix,
 * not the accumulated translation-unit table on every function replay. */
bool zero_cc_static_local_patch_init(ZeroCCCompiler *c, ZeroCCSym *sym) {
    size_t first_edge = c->out.data_reloc_count;
    if (!zc_static_local_write_init(c, sym)) return false;
    for (size_t r = first_edge; r < c->out.data_reloc_count; r++) {
        const ZeroCCDataReloc *dr = &c->out.data_relocs[r];
        if (dr->target_kind != 4) continue;
        /* Kind 4 stores both the absolute target and the byte addend. */
        size_t slot = dr->target_data_offset - dr->rodata_offset;
        for (size_t i = 0; i < c->loc.count; i++) {
            ZeroCCSym *target = &c->loc.syms[i];
            if (target->is_static_local && target->static_data_offset == slot &&
                strcmp(target->static_global_name, dr->target_extern_name) == 0) {
                target->static_addr_taken = true;
                break;
            }
        }
    }
    return true;
}
