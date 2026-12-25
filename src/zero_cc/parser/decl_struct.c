#include "zero_cc/parser/decl_struct.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/types/types.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/parser/const_eval.h"
#include "zero_cc/parser/decl_enum.h"
#include "zero_cc/parser/decl_member_ptr.h"
#include "zero_cc/parser/type_parser.h"
#include "zero_cc/parser/ast_expr.h"
#include "zero_cc/parser/zero_cc_declarator_stack.h"
#include "zero_cc/parser/vla_struct.h"

void zero_cc_sync_globals_with_struct(ZeroCCCompiler *c, const char *name, const ZeroCCType *complete) {
    if (!c || !name || name[0] == '\0' || !complete) return;
    for (size_t i = 0; i < c->syms.global_var_count; i++) {
        zero_cc_type_sync_struct(&c->syms.global_vars[i].type, name, complete);
    }
    for (size_t i = 0; i < c->syms.function_count; i++) {
        zero_cc_type_sync_struct(&c->syms.functions[i].return_type, name, complete);
        for (size_t p = 0; p < c->syms.functions[i].param_count; p++) {
            zero_cc_type_sync_struct(&c->syms.functions[i].param_types[p], name, complete);
        }
    }
    /* Struct member tables: a self-referential pointer member
     * (`struct S { ...; struct S *next; }`) recorded the pointee as an
     * INCOMPLETE snapshot while the body was being parsed.  Without this
     * refresh the pointee stays fieldless forever, member access through
     * it (`t.next->d`) falls back to the lenient int default, and the
     * lowering loads a scalar from the garbage pointer (segfault). */
    for (size_t i = 0; i < c->syms.struct_count; i++) {
        ZeroCCType *st2 = &c->syms.structs[i].type;
        for (size_t mi = 0; mi < st2->member_count; mi++) {
            if (st2->members[mi].base) {
                zero_cc_type_sync_struct(st2->members[mi].base, name, complete);
            }
        }
    }
}



static ZeroCCASTArena *zc_ensure_tu_ast_arena(ZeroCCCompiler *c) {
    if (!c->tu_ast_arena) {
        ZeroCCASTArena *a = (ZeroCCASTArena *)malloc(sizeof(ZeroCCASTArena));
        if (a) {
            zero_cc_ast_arena_init(a, 1024);
            c->tu_ast_arena = a;
        }
    }
    return (ZeroCCASTArena *)c->tu_ast_arena;
}

/* M3: the struct/union member table is heap-backed (it was a fixed 64-entry
 * array and the 65th+ member was silently dropped). Reserve one slot for the
 * next member; on OOM report a clean fatal diagnostic (had_error => no binary). */
static bool struct_member_room(ZeroCCCompiler *c, ZeroCCType *st) {
    if (zero_cc_type_reserve_members(st, st->member_count + 1)) return true;
    diag_report_error_at_token(c, "out of memory adding struct member");
    return false;
}

/* C99 6.7.2.1: build the element type of a multi-dimensional array member
 * from the scalar/inner element and the per-dimension counts (dims[0] is
 * the OUTERMOST, written first in source).  `char m[2][2]` must have element
 * type `char[2]`, not a flattened `char` - flattening makes `m[1]` a single
 * byte instead of a 2-byte row (c-torture pr60017).  One-dimensional
 * members (ndims <= 1) are returned unchanged. */
static ZeroCCType zero_cc_member_nest_array_elem(ZeroCCType elem, const size_t *dims, int ndims) {
    for (int di = ndims - 1; di >= 1; di--) {
        if (dims[di] == 0) continue;
        ZeroCCType arr;
        memset(&arr, 0, sizeof(arr));
        arr.tag = TYPE_ARRAY;
        arr.base = zero_cc_type_alloc_base(&elem);
        arr.size = elem.size * dims[di];
        arr.align = elem.align;
        arr.array_len = dims[di];
        arr.is_const = elem.is_const;
        arr.is_volatile = elem.is_volatile;
        arr.is_restrict = elem.is_restrict;
        arr.is_atomic = elem.is_atomic;
        elem = arr;
    }
    return elem;
}


/* Array-member element type. Sprint 522: `_Complex double a[2]` needs a
 * complex element (not a 16-byte double + scalar marker); see OKF. */
static ZeroCCType zc_member_array_elem_type(ZeroCCStructMember *m, size_t base_size, size_t base_align,
                                            bool is_const, bool is_volatile, bool is_complex) {
    ZeroCCType elem_t;
    if (m->base) elem_t = *m->base;
    else { memset(&elem_t, 0, sizeof(elem_t)); elem_t.tag = m->tag; elem_t.align = base_align;
           elem_t.size = is_complex ? base_size / 2 : base_size; } /* base_size is doubled */
    elem_t.is_const = is_const; elem_t.is_volatile = is_volatile;
    elem_t.is_atomic |= m->is_atomic;
    /* Sprint 527: long double array member element keeps the LD flavor
     * (16B stride, x87 variadic class); without it a[1] read at +8. */
    if (m->is_long_double) elem_t.is_long_double = true;
    /* Sprint 531: float128/decimal flavor likewise (527: LD only); 1243: plain char. */
    elem_t.is_float128 |= m->is_float128, elem_t.is_plain_char |= m->is_plain_char && elem_t.tag != TYPE_PTR;
    if (m->dec_width) zero_cc_type_set_decimal_width(&elem_t, m->dec_width);
    if (is_complex && !elem_t.is_complex) { elem_t = zero_cc_type_complex(&elem_t); m->is_complex = false; }
    return elem_t;
}

/* Synthesize a scalar pointee when there is no parsed typedef/base. */
static ZeroCCType zc_member_pointee(const ZeroCCStructMember *m, ZeroCCTokType token,
                                    size_t size, size_t align, bool is_const, bool is_volatile, bool is_long_double) {
    ZeroCCType t = {0};
    t.tag = token == TK_VOID ? TYPE_VOID : m->tag; /* void * compat: c-torture pr42730/pta-1 */
    t.size = m->dec_width ? m->dec_width / 8 : size;
    t.align = m->dec_width ? m->dec_width / 8 : align;
    t.is_const = is_const, t.is_volatile = is_volatile;
    t.is_plain_char = t.tag != TYPE_VOID && m->is_plain_char;
    t.is_float128 = m->is_float128, t.is_long_double = is_long_double;
    zero_cc_type_set_decimal_width(&t, m->dec_width);
    return t;
}

/* Parse an abstract parameter list `( ... )` (the token at c->lex.token_pos is
 * the opening '(') into a POOL-resident ZeroCCType array in fn_params form
 * (the same representation the declarator stack stores on function types).
 * Each parameter is an abstract declarator: its type via
 * zero_cc_parse_type_name_at_pos (stars/qualifiers/array suffixes included),
 * then an optional parameter name + declarator suffix.  `...` ->
 * *out_variadic; `()`/`(void)` -> NULL/0 (the ZeroCCType->TypeInfo
 * conversion reads NULL/0 fn_params as "no prototype" - the lenient
 * pre-existing behavior for these members).
 *
 * Struct/union function-pointer members store the pointee's prototype on
 * the member's RETURN-type base (m->base->fn_params, see
 * zero_cc_member_attach_fn_params) so a struct reconstructed by
 * zero_cc_type_to_typeinfo (e.g. the cast base `((struct V*)p)->f(...)` in
 * sqlite3.c's memdbDlSym) keeps the member call's argument/return types
 * instead of degrading to a no-prototype fnptr. */
static void zc_parse_member_fn_params(ZeroCCCompiler *c, ZeroCCType **out_params,
                                      size_t *out_count, bool *out_variadic)
{
    *out_params = NULL;
    *out_count = 0;
    *out_variadic = false;
    if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_LPAREN) return;
    c->lex.token_pos++; /* ( */
    ZeroCCType *tmp = NULL;
    size_t cap = 0, n = 0;
    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RPAREN) {
        if (n > 0 && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) c->lex.token_pos++;
        if (c->lex.token_pos >= c->lex.token_count) break;
        if (c->lex.tokens[c->lex.token_pos].type == TK_ELLIPSIS) {
            c->lex.token_pos++;
            *out_variadic = true;
            break;
        }
        if (c->lex.tokens[c->lex.token_pos].type == TK_VOID &&
            c->lex.token_pos + 1 < c->lex.token_count && c->lex.tokens[c->lex.token_pos + 1].type == TK_RPAREN) {
            c->lex.token_pos++; /* `void` alone = no parameters */
            break;
        }
        size_t p = c->lex.token_pos;
        ZeroCCType pt = zero_cc_parse_type_name_at_pos(c, &p);
        if (p == c->lex.token_pos) p++; /* error recovery: never spin */
        c->lex.token_pos = p;
        if (n >= cap) {
            cap = cap ? cap * 2 : 8;
            ZeroCCType *nt = (ZeroCCType *)realloc(tmp, cap * sizeof(ZeroCCType));
            if (!nt) break;
            tmp = nt;
        }
        tmp[n++] = pt;
        /* Optional parameter name + declarator suffix (`x`, `x[4]`, `(args)`). */
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT) c->lex.token_pos++;
        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
            int d = 1;
            c->lex.token_pos++;
            while (c->lex.token_pos < c->lex.token_count && d > 0) {
                if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) d++;
                else if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) d--;
                c->lex.token_pos++;
            }
        }
        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
            int d = 1;
            c->lex.token_pos++;
            while (c->lex.token_pos < c->lex.token_count && d > 0) {
                if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) d++;
                else if (c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) d--;
                c->lex.token_pos++;
            }
        }
    }
    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
    if (n > 0) {
        *out_params = (ZeroCCType *)zero_cc_type_pool_alloc_fn_params(n);
        if (*out_params) memcpy(*out_params, tmp, n * sizeof(ZeroCCType));
        *out_count = n;
    }
    free(tmp);
}

/* `T *a[N]` is an array of N pointers.  The member parser builds the pointer
 * (tag=PTR, base=pointee); turn it into TYPE_ARRAY-of-pointer when the
 * declarator has an array suffix (previously the array dimension was dropped
 * for pointer members, so `a[1]` indexed past a single pointer). */
static void zero_cc_member_make_ptr_array(ZeroCCStructMember *m,
                                          const size_t *dims, int ndims) {
    ZeroCCType pt;
    memset(&pt, 0, sizeof(pt));
    int psz = type_get_target_ptr_size();
    pt.tag = TYPE_PTR;
    pt.size = (size_t)psz;
    pt.align = (size_t)psz;
    pt.base = m->base;
    /* Sprint 531: element of `int (*fp[2])(void)` is the fnptr. */
    pt.is_func_ptr = m->is_func_ptr;
    m->is_func_ptr = false;
    /* Multi-dim pointer arrays nest (`int *a[2][3]`). */
    pt = zero_cc_member_nest_array_elem(pt, dims, ndims);
    m->tag = TYPE_ARRAY;
    m->base = zero_cc_type_alloc_base(&pt);
}

/* Sprint 531: typedef'd array member (`I2 a;`) arrives TYPE_STRUCT
 * with base = array type (one init leaf); unwrap to TYPE_ARRAY with
 * base = element. Declarator dims (`I2 a[3]`) already nest. */
static void zc_member_unwrap_typedef_array(ZeroCCStructMember *m,
                                           bool is_ptr, bool is_array) {
    if (is_ptr || is_array || !m->base || m->base->tag != TYPE_ARRAY ||
        !m->base->base)
        return;
    ZeroCCType el = *m->base->base;
    if (m->is_const) el.is_const = true;
    if (m->is_volatile) el.is_volatile = true;
    m->tag = TYPE_ARRAY;
    m->base = zero_cc_type_alloc_base(&el);
    if (el.is_long_double) m->is_long_double = true;
    if (el.is_float128) m->is_float128 = true;
    if (el.is_decimal) m->is_decimal = true;
}

/* Each group forms one function, so only its innermost star is a
 * function pointer. Other stars in that group are plain pointer layers. */
static void zc_member_finish_fnptr(ZeroCCCompiler *c, ZeroCCStructMember *m, size_t ptr_start,
                                    int ptr_depth, int star_count, size_t flat_star_start,
                                  const int star_group_depth[8], ZeroCCType *member_fnp,
                                  size_t member_fnp_count, bool member_fnp_variadic,
                                  ZeroCCType *const level_fnp[9], const size_t level_fnp_n[9],
                                  const bool level_fnp_var[9]) {
    if (flat_star_start != SIZE_MAX) {
        zc_member_wrap_decl_ptrs(c, m, ptr_start, ptr_depth);
        m->is_func_ptr = true;
        zero_cc_member_attach_fn_params(m, member_fnp, member_fnp_count, member_fnp_variadic);
        for (int k = 0; m->base && k < star_count - 1; k++) {
            ZeroCCType ptr = zc_member_qualified_ptr(c, &flat_star_start, m->base);
            ptr.is_func_ptr = k == 0;
            m->base = zero_cc_type_alloc_base(&ptr);
        }
        m->is_func_ptr = star_count == 1;
        return;
    }
    int last_star_of_depth[9];
    for (int G = 0; G < 9; G++) last_star_of_depth[G] = -1;
    for (int k = 0; k < star_count && k < 8; k++)
        last_star_of_depth[star_group_depth[k]] = k;
    int entry_fp_star = last_star_of_depth[1];
    m->is_func_ptr = (entry_fp_star == 0);
    zc_member_wrap_decl_ptrs(c, m, ptr_start, ptr_depth);
    for (int k = 1; k < star_count && k < 8; k++) {
        zero_cc_member_wrap_ptr_levels(m, 1);
        if (m->base &&
            last_star_of_depth[star_group_depth[k]] == k) {
            /* Innermost star of its group: a true
             * function-pointer level (flag + the
             * prototype of the function its group
             * forms). */
            m->base->is_func_ptr = true;
            ZeroCCType *lf = NULL;
            size_t ln = 0;
            bool lvar = false;
            if (star_group_depth[k] == 1) {
                lf = member_fnp;
                ln = member_fnp_count;
                lvar = member_fnp_variadic;
            } else if (star_group_depth[k] < 9) {
                lf = level_fnp[star_group_depth[k]];
                ln = level_fnp_n[star_group_depth[k]];
                lvar = level_fnp_var[star_group_depth[k]];
            }
            if (lf) {
                m->base->fn_params = lf;
                m->base->fn_param_count = ln;
                m->base->fn_is_variadic = lvar;
            }
        }
    }
    if (entry_fp_star == 0) {
        zero_cc_member_attach_fn_params(m, member_fnp, member_fnp_count,
                                        member_fnp_variadic);
    }
}

static void zero_cc_setup_bitfield_type(ZeroCCCompiler *c, ZeroCCStructMember *m,
                                               ZeroCCTokType mt, const char *type_ident,
                                               bool is_unsigned, bool is_signed_kw) {
    if (mt == TK_CHAR && !is_unsigned && !is_signed_kw) {
        /* Plain char bit-field: signedness is the target ABI's. */
        m->tag = zc_plain_char_unsigned(c) ? TYPE_UINT8 : TYPE_INT8;
        m->is_signed = !zc_plain_char_unsigned(c);
        m->is_plain_char = true;
    } else if (mt == TK_BOOL_KW) {
        /* _Bool bit-field: reads back 0/1, never a signed 1-bit -1. */
        m->tag = TYPE_BOOL;
        m->is_signed = false;
    } else if (mt == TK_CHAR) {
        m->tag = is_unsigned ? TYPE_UINT8 : TYPE_INT8;
        m->is_signed = !is_unsigned;
    } else if (mt == TK_SHORT) {
        m->tag = is_unsigned ? TYPE_UINT16 : TYPE_INT16;
        m->is_signed = !is_unsigned;
    } else if (mt == TK_INT) {
        m->tag = is_unsigned ? TYPE_UINT32 : TYPE_INT32;
        m->is_signed = !is_unsigned;
    } else if (mt == TK_LONG || mt == TK_VOID) {
        m->tag = is_unsigned ? TYPE_UINT64 : TYPE_INT64;
        m->is_signed = !is_unsigned;
    } else if (mt == TK_IDENT) {
        int k128 = zc_name_int128_kind(type_ident);
        if (k128) {
            m->tag = (k128 == 2 || is_unsigned) ? TYPE_UINT128 : TYPE_INT128;
            m->is_signed = (k128 != 2 && !is_unsigned);
            return;
        }
        ZeroCCType *td = zero_cc_find_typedef(c, type_ident);
        if (!td) td = zero_cc_find_enum(c, type_ident);
        if (td && td->tag == TYPE_BOOL) {
            m->tag = TYPE_BOOL;
            m->is_signed = false;
        } else if ((td && td->tag == TYPE_ENUM) || zero_cc_find_enum(c, type_ident)) {
            m->tag = TYPE_UINT32;
            m->is_signed = false;
        } else if (td && (td->tag == TYPE_UINT8 || td->tag == TYPE_UINT16 ||
                          td->tag == TYPE_UINT32 || td->tag == TYPE_UINT64)) {
            m->tag = td->tag;
            m->is_signed = false;
        } else if (td) {
            m->tag = td->tag;
            m->is_signed = !is_unsigned;
        } else {
            m->tag = is_unsigned ? TYPE_UINT32 : TYPE_INT32;
            m->is_signed = !is_unsigned;
        }
    } else {
        m->tag = is_unsigned ? TYPE_UINT32 : TYPE_INT32;
        m->is_signed = !is_unsigned;
    }
}

bool zero_cc_consume_packed_attr_at(ZeroCCCompiler *c, size_t *pos) {
    size_t start = *pos;
    while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_IDENT &&
           strcmp(c->lex.tokens[*pos].str_val, "__zc_packed__") == 0) (*pos)++;
    return *pos != start;
}

bool zero_cc_consume_packed_attr(ZeroCCCompiler *c) {
    return zero_cc_consume_packed_attr_at(c, &c->lex.token_pos);
}

/* Sprint 450: GCC bit-field layout.  Fields pack at the next free bit;
 * a field whose declared type is wider than its predecessors does NOT
 * start a new aligned allocation unit (`struct { unsigned a:3;
 * unsigned long long c:40; }` is 8 bytes with c at bit 8).  The one
 * placement constraint is the straddle rule: a field may not cross a
 * boundary of its declared type's size, so a field that would straddle
 * moves to the next such boundary.  Under __attribute__((packed)) or
 * any #pragma pack in effect the straddle rule is dropped and fields
 * pack bit-by-bit.  A zero-width field aligns the bit position to its
 * declared type's boundary in all modes.  An explicit aligned(N)
 * larger than the declared type aligns the field's container.
 *
 * The member records the container start (bit position rounded down
 * to the declared type's size) as its byte offset and the position
 * within the container as bit_offset, so bit_offset + bit_width never
 * exceeds the declared type's width outside packed layout. */
static void zc_bitfield_place(size_t *bit_pos, size_t type_size,
                              unsigned bit_width, bool packed_layout,
                              size_t member_align,
                              size_t *out_offset, uint8_t *out_bit_offset) {
    size_t unit_bits = type_size * 8;
    if (member_align > type_size && member_align > 0)
        *bit_pos = (*bit_pos + member_align * 8 - 1) & ~(member_align * 8 - 1);
    if (bit_width == 0) {
        if (unit_bits > 0)
            *bit_pos = (*bit_pos + unit_bits - 1) & ~(unit_bits - 1);
        *out_offset = *bit_pos / 8;
        *out_bit_offset = 0;
        return;
    }
    if (!packed_layout && unit_bits > 0 &&
        (*bit_pos % unit_bits) + bit_width > unit_bits)
        *bit_pos = (*bit_pos + unit_bits - 1) & ~(unit_bits - 1);
    size_t container = unit_bits ? (*bit_pos - (*bit_pos % unit_bits)) : *bit_pos;
    *out_offset = container / 8;
    *out_bit_offset = (uint8_t)(*bit_pos - container);
    *bit_pos += bit_width;
}

/* Sprint 450: __attribute__((packed)) after the closing brace is only
 * known once the body has been laid out with natural rules, so the
 * member offsets are recomputed with packed rules (bit-fields pack
 * bit-by-bit, other members at the next byte).  Anonymous groups move
 * as an opaque block (their inner layout is not redone) and unnamed
 * zero-width fields, which leave no member record, cannot be
 * replayed.  Returns the end bit position. */
static size_t zc_relayout_packed(ZeroCCType *st) {
    size_t bit_pos = 0;
    for (size_t i = 0; i < st->member_count; i++) {
        ZeroCCStructMember *m = &st->members[i];
        if (m->anon_depth > 0 && m->anon_lens[m->anon_depth - 1] > 1) {
            size_t glen = m->anon_lens[m->anon_depth - 1];
            if (i + glen > st->member_count) glen = st->member_count - i;
            size_t span = 0;
            for (size_t k = 0; k < glen; k++) {
                size_t end = st->members[i + k].offset + st->members[i + k].size;
                if (end > span) span = end;
            }
            size_t new_off = (bit_pos + 7) / 8;
            size_t delta = new_off - m->offset;
            for (size_t k = 0; k < glen; k++) st->members[i + k].offset += delta;
            bit_pos = (new_off + (span - m->offset + delta)) * 8;
            i += glen - 1;
            continue;
        }
        if (m->is_bitfield) {
            size_t off;
            uint8_t boff;
            zc_bitfield_place(&bit_pos, m->size, m->bit_width, true, 0,
                              &off, &boff);
            m->offset = off;
            m->bit_offset = boff;
        } else {
            m->offset = (bit_pos + 7) / 8;
            bit_pos = (m->offset + m->size) * 8;
        }
    }
    return bit_pos;
}

/* Keep the large declarator scratch out of the recursive body frame.
 * Only a parenthesized member declarator with an array suffix needs it. */
static __attribute__((noinline)) void zc_parse_member_pointee_array(
    ZeroCCCompiler *c, ZeroCCASTArena *arena, size_t paren_start,
    ZeroCCType elem, ZeroCCType *out)
{
    c->lex.token_pos = paren_start;
    if (!arena) return;
    ZeroCCDeclarator d;
    if (zero_cc_parse_declarator(c, arena, NULL, &d, false))
        *out = zero_cc_declarator_apply(&d, elem);
    zero_cc_declarator_free(&d);
}

ZeroCCType zero_cc_parse_struct_body(ZeroCCCompiler *c, bool is_union) {
    ZeroCCType st; memset(&st, 0, sizeof(st));
    st.tag = is_union ? TYPE_UNION : TYPE_STRUCT;
    bool is_packed = (c->default_pack == 1);
    if (c->pend.struct_packed) {
        is_packed = true;
        c->pend.struct_packed = false;
    }
    is_packed |= zero_cc_consume_packed_attr(c);
    int orig_pack = c->default_pack;
    /* Resolve #pragma pack in effect at this token position */
    c->default_pack = 0;
    for (size_t pi = 0; pi < c->pack_ev_n && c->pack_ev_tok[pi] <= c->lex.token_pos; pi++)
        c->default_pack = c->pack_ev_val[pi];
    if (is_packed) c->default_pack = 1;
    size_t current_offset = 0;
    size_t max_size = 0;
    st.align = 1;
    /* Sprint 450: bit-field layout tracks the absolute bit position of
     * the next free bit.  Invariant: current_offset is always
     * ceil(bf_bit_pos / 8) after a bit-field, and bf_bit_pos is
     * current_offset * 8 after any non-bit-field member, so the two
     * never disagree about where the next member starts. */
    size_t bf_bit_pos = 0;
    bool in_bitfield = false;
    /* Packed attribute / #pragma pack in effect: bit-fields pack
     * bit-by-bit without the straddle rule (GCC). */
    bool packed_layout = is_packed || c->default_pack > 0;
    /* Alignment contributed by unnamed bit-fields: ignored by the
     * x86-64/RISC-V ABIs, counted by AAPCS/AAPCS64.  Named members
     * contribute through their stored m->align (see the st.align
     * recompute at the end of the body). */
    size_t bf_unnamed_align = 1;
    size_t anon_align_max = 1;

    if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
        c->lex.token_pos++;
    }

    while (c->lex.tokens[c->lex.token_pos].type != TK_RBRACE && c->lex.tokens[c->lex.token_pos].type != TK_EOF) {
        skip_c23_attributes(c);
        size_t iter_start = c->lex.token_pos;
        size_t member_align = 0;
        if (c->lex.tokens[c->lex.token_pos].type == TK_ALIGNAS) {
            c->lex.token_pos++;
            if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                c->lex.token_pos++;
                int64_t align_val = zero_cc_eval_const_expr(c);
                if (align_val > 0) member_align = (size_t)align_val;
                if (c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
            }
        }
        {
            size_t probe = 0;
            while (zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) {
                if (probe > member_align) member_align = probe;
            }
        }
        /* GNU vector member: `__attribute__((__vector_size__(N))) float mVec;`
         * - probe the preprocessor marker before the element type. */
        size_t member_vec_size = 0;
        {
            size_t save = c->lex.token_pos;
            size_t probe = 0;
            if (zero_cc_parse_vector_attr(c, &c->lex.token_pos, &probe)) {
                ZeroCCTokType nt = c->lex.token_pos < c->lex.token_count ? c->lex.tokens[c->lex.token_pos].type : TK_EOF;
                if (nt == TK_INT || nt == TK_CHAR || nt == TK_SHORT || nt == TK_LONG ||
                    nt == TK_SIGNED || nt == TK_UNSIGNED || nt == TK_FLOAT_KW ||
                    nt == TK_DOUBLE_KW || nt == TK_BOOL_KW) {
                    member_vec_size = probe;
                } else {
                    c->lex.token_pos = save;
                }
            }
        }
        ZeroCCTokType mt = c->lex.tokens[c->lex.token_pos].type;
        if (mt == TK_STATIC_ASSERT) {
            c->lex.token_pos++;
            if (c->lex.tokens[c->lex.token_pos].type != TK_LPAREN) {
                diag_report_error_at_token(c, "Expected '(' after _Static_assert");
                return st;
            }
            c->lex.token_pos++;
            int64_t val = zero_cc_eval_const_expr(c);
            if (c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                c->lex.token_pos++;
                if (c->lex.tokens[c->lex.token_pos].type == TK_STRING) c->lex.token_pos++;
                if (c->lex.tokens[c->lex.token_pos].type != TK_RPAREN) {
                    diag_report_error_at_token(c, "Expected ')' after message");
                    return st;
                }
                c->lex.token_pos++;
            } else if (c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
                c->lex.token_pos++;
            } else {
                diag_report_error_at_token(c, "Expected ')' or ',' after constant expression");
                return st;
            }
            if (c->lex.tokens[c->lex.token_pos].type != TK_SEMI) {
                diag_report_error_at_token(c, "Expected ';' after _Static_assert");
                return st;
            }
            c->lex.token_pos++;
            if (val == 0) {
                diag_report_error_at_token(c, "Static assertion failed");
                return st;
            }
            continue;
        }

        /* Nested struct/union/enum or anonymous member.  A run of leading
         * qualifiers may precede the keyword (`const struct S *p;`): probe
         * past them so the branch fires, then consume them here. */
        {
            size_t st_probe = c->lex.token_pos;
            bool st_base_const = false;
            bool st_base_volatile = false;
            while (st_probe < c->lex.token_count &&
                   (c->lex.tokens[st_probe].type == TK_CONST ||
                    c->lex.tokens[st_probe].type == TK_VOLATILE ||
                    c->lex.tokens[st_probe].type == TK_RESTRICT)) st_probe++;
            mt = (st_probe != c->lex.token_pos && st_probe < c->lex.token_count &&
                  (c->lex.tokens[st_probe].type == TK_STRUCT ||
                   c->lex.tokens[st_probe].type == TK_UNION ||
                   c->lex.tokens[st_probe].type == TK_ENUM)) ?
                 c->lex.tokens[st_probe].type : mt;
            if (mt == TK_STRUCT || mt == TK_UNION || mt == TK_ENUM) {
            bool is_enum = (mt == TK_ENUM);
            bool inner_is_union = (mt == TK_UNION);
            /* Consume the leading qualifiers probed above (they precede
             * the struct keyword when present). */
            while (c->lex.token_pos < c->lex.token_count &&
                   (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                    c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
                    c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT)) {
                if (c->lex.tokens[c->lex.token_pos].type == TK_CONST) st_base_const = true;
                if (c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) st_base_volatile = true;
                c->lex.token_pos++;
            }
            c->lex.token_pos++;
            bool nested_packed = zero_cc_consume_packed_attr(c);
            char inner_tag[128] = "";
            if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                strcmp(c->lex.tokens[c->lex.token_pos].str_val, "__zc_packed__") != 0) {
                snprintf(inner_tag, sizeof(inner_tag), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                c->lex.token_pos++;
            }
            nested_packed |= zero_cc_consume_packed_attr(c);
            ZeroCCType inner_type;
            memset(&inner_type, 0, sizeof(inner_type));
            inner_type.tag = is_enum ? TYPE_ENUM : (inner_is_union ? TYPE_UNION : TYPE_STRUCT);
            inner_type.size = is_enum ? 4 : 0;
            inner_type.align = is_enum ? 4 : 1;
            if (inner_tag[0] != '\0') {
                snprintf(inner_type.struct_name, sizeof(inner_type.struct_name), "%s", inner_tag);
            }
            /* C23: `enum e : <type> { ... }` member - the fixed type
             * (if any) sits between the tag and the body. */
            ZCEnumUnderlying und;
            memset(&und, 0, sizeof(und));
            if (is_enum) und = zero_cc_parse_enum_underlying(c);
            if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
                if (is_enum) {
                    c->lex.token_pos++;
                    zc_enum_apply_underlying(&inner_type, &und);
                    zero_cc_parse_enum_members(c, &und, inner_type.struct_name);
                    if (inner_tag[0] != '\0') {
                        zero_cc_register_enum(c, inner_tag, inner_type);
                    }
                } else {
                    int saved_p = c->default_pack;
                    if (nested_packed) c->default_pack = 1;
                    inner_type = zero_cc_parse_struct_body(c, inner_is_union);
                    if (nested_packed) inner_type.align = 1;
                    c->default_pack = saved_p;
                    if (inner_tag[0] != '\0') {
                        snprintf(inner_type.struct_name, sizeof(inner_type.struct_name), "%s", inner_tag);
                        zero_cc_register_struct(c, inner_tag, inner_type);
                        zero_cc_note_members_array(c, inner_type.members);
                    } else if (c->lex.tokens[c->lex.token_pos].type != TK_SEMI) {
                        snprintf(inner_type.struct_name, sizeof(inner_type.struct_name),
                                 "__anon_%s_%zu", inner_is_union ? "union" : "struct",
                                 c->anon_struct_seq++);
                        zero_cc_register_struct(c, inner_type.struct_name, inner_type);
                        zero_cc_note_members_array(c, inner_type.members);
                    }
                }
            } else if (inner_tag[0] != '\0') {
                if (is_enum) {
                    ZeroCCType *found = zero_cc_find_enum(c, inner_tag);
                    if (found) inner_type = *found;
                } else {
                    ZeroCCType *found = zero_cc_find_struct(c, inner_tag);
                    if (found) inner_type = *found;
                }
            }

            /* Qualifiers after the type specifier qualify the same base
             * as leading qualifiers; do not consume qualifiers after '*'. */
            while (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                   c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) {
                st_base_const |= c->lex.tokens[c->lex.token_pos].type == TK_CONST;
                st_base_volatile |= c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE;
                c->lex.token_pos++;
            }

            if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
                /* Anonymous struct or union member */
                c->lex.token_pos++;
                if (in_bitfield) {
                    in_bitfield = false;
                }
                size_t anon_align = inner_type.align > 0 ? inner_type.align : 1;
                if (member_align > anon_align) anon_align = member_align;
                if (anon_align > st.align) st.align = anon_align;
                if (anon_align > anon_align_max) anon_align_max = anon_align;

                size_t anon_offset = 0;
                if (is_union) {
                    anon_offset = 0;
                    if (inner_type.size > max_size) max_size = inner_type.size;
                } else {
                    anon_offset = (current_offset + anon_align - 1) & ~(anon_align - 1);
                    current_offset = anon_offset + inner_type.size;
                    bf_bit_pos = current_offset * 8;
                }

                /* Flatten inner members into current struct/union */
                for (size_t i = 0; i < inner_type.member_count; i++) {
                    if (struct_member_room(c, &st)) {
                        ZeroCCStructMember *m = &st.members[st.member_count++];
                        *m = inner_type.members[i];
                        m->offset += anon_offset;
                        if (i == 0 && !is_enum && m->anon_depth < ZERO_CC_MAX_ANON_DEPTH) {
                            uint8_t d = m->anon_depth++;
                            m->anon_lens[d] = (uint16_t)(inner_type.member_count > 65535 ? 65535 : inner_type.member_count);
                            if (inner_is_union) m->anon_union_mask |= (uint8_t)(1u << d);
                        }
                    }
                }
                /* The flattened anonymous struct's own members array is
                 * orphaned (entries were COPIES above) - but ONLY when the
                 * inner aggregate is anonymous: a named inner tag was
                 * registered in the struct registry (above) and its entry
                 * still references the array, which the compiler's
                 * members_arrays list then owns (zero_cc_compiler_free
                 * releases it; the old unconditional free() was a latent
                 * double free for named inners). */
                if (inner_tag[0] == '\0' && inner_type.members &&
                    !is_enum) {
                    free(inner_type.members);
                }
                continue;
            }

            /* Named struct/union member */
            {
                size_t probe = 0;
                while (zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) {
                    if (probe > member_align) member_align = probe;
                }
                /* GNU vector_size trailing the member declarator
                 * (Sprint 569): `int v __attribute__((vector_size(16)));` */
                if (member_vec_size == 0 &&
                    zero_cc_parse_vector_attr(c, &c->lex.token_pos, &probe)) {
                    member_vec_size = probe;
                    if (probe > member_align) member_align = probe;
                }
                zero_cc_skip_mode_attr(c);
            }
            bool is_ptr = false;
            int ptr_depth = 0;
            bool nested_ptr_is_restrict = false;
            bool nested_ptr_is_atomic = false;
            while (c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
                is_ptr = true;
                ptr_depth++;
                c->lex.token_pos++;
                while (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                       c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
                       c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT ||
                       c->lex.tokens[c->lex.token_pos].type == TK_ATOMIC) {
                    if (c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT) nested_ptr_is_restrict = true;
                    if (c->lex.tokens[c->lex.token_pos].type == TK_ATOMIC) nested_ptr_is_atomic = true;
                    c->lex.token_pos++;
                }
            }
            (void)nested_ptr_is_restrict; (void)nested_ptr_is_atomic;
            /* Sprint 72: function-pointer member with a struct/union/enum
             * return type (`struct B *(*chunkfun)(void *, long);`) - the
             * `(` after the star run is a funcptr declarator (same shape
             * as the generic member path).  The member is a plain 8-byte
             * pointer; is_func_ptr marks that the pointee is a function
             * returning the member's own type (`struct B *`). */
            bool dcl_is_fnptr = false;
            /* Sprint 531: `struct B *(*fp[2])(void)` dims inside group. */
            size_t dcl_fnptr_dims[8] = {0};
            int dcl_fnptr_ndims = 0;
            char mname[128] = "";
            /* Pointee prototype for a fnptr member (dcl path). */
            ZeroCCType *dcl_fnp = NULL;
            size_t dcl_fnp_count = 0;
            bool dcl_fnp_variadic = false;
            ZeroCCType dcl_ptr_array_type = {0};
            if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN &&
                c->lex.token_pos + 1 < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos + 1].type == TK_STAR) {
                size_t dcl_paren_start = c->lex.token_pos;
                c->lex.token_pos++; /* ( */
                c->lex.token_pos++; /* * */
                dcl_is_fnptr = true;
                is_ptr = true;
                if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                    snprintf(mname, sizeof(mname), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                    c->lex.token_pos++;
                }
                while (c->lex.token_pos < c->lex.token_count &&
                       c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET &&
                       dcl_fnptr_ndims < 8) {
                    c->lex.token_pos++;
                    int64_t dim = 0;
                    if (c->lex.token_pos < c->lex.token_count &&
                        c->lex.tokens[c->lex.token_pos].type != TK_RBRACKET &&
                        zc_typedef_dim_is_const(c, c->lex.token_pos)) {
                        dim = zero_cc_eval_const_expr(c);
                    }
                    if (c->lex.token_pos < c->lex.token_count &&
                        c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET)
                        c->lex.token_pos++;
                    dcl_fnptr_dims[dcl_fnptr_ndims++] = dim > 0 ? (size_t)dim : 0;
                }
                if (c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
                if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                    ZeroCCType elem = inner_type;
                    elem.is_const |= st_base_const;
                    elem.is_volatile |= st_base_volatile;
                    for (int pi = 0; pi < ptr_depth; pi++) elem = zero_cc_type_ptr(&elem);
                    zc_parse_member_pointee_array(c, zc_ensure_tu_ast_arena(c),
                                                  dcl_paren_start, elem, &dcl_ptr_array_type);
                    dcl_is_fnptr = false;
                }
                /* Parse the pointee's parameter list so the fnptr member
                 * carries its prototype (see zc_parse_member_fn_params). */
                if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                    zc_parse_member_fn_params(c, &dcl_fnp, &dcl_fnp_count, &dcl_fnp_variadic);
                }
            } else if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                snprintf(mname, sizeof(mname), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                c->lex.token_pos++;
                skip_c23_attributes(c);
            }
            size_t elem_count = 1;
            size_t dims[8] = {0};
            int ndims = 0;
            bool is_flexible = false;
            bool is_array = false;
            if (dcl_fnptr_ndims > 0) {
                is_array = true;
                for (int di = 0; di < dcl_fnptr_ndims; di++) {
                    dims[ndims++] = dcl_fnptr_dims[di];
                    elem_count *= dcl_fnptr_dims[di] ? dcl_fnptr_dims[di] : 1;
                    if (dcl_fnptr_dims[di] == 0) is_flexible = true;
                }
            }
            /* GNU variably-modified member (`char b[argc];`): the dimension
             * is a runtime expression parsed into the TU arena. At most one
             * runtime dimension per member (c-torture nested-1.c). */
            bool member_vla = false;
            size_t member_vla_expr = 0;
            int member_vla_count = 0;
            /* Multi-dimensional arrays: T a[d1][d2]... (C99 6.7.2.1).
             * Dimensions are constant expressions (6.7.2.1p3). */
            while (c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                is_array = true;
                c->lex.token_pos++;
                size_t dim = 1;
                if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) {
                    is_flexible = true;
                    dim = 0;
                } else if (zc_typedef_dim_is_const(c, c->lex.token_pos)) {
                    int64_t cd = zero_cc_eval_const_expr(c);
                    if (cd >= 0) { dim = (size_t)cd; if (cd == 0) is_flexible = true; }
                } else if (is_union) {
                    diag_report_error_at_token(c,
                        "union member with variably-modified type is not supported");
                    member_vla_count = 2; /* suppress later handling */
                    c->lex.token_pos++;
                    dim = 1;
                } else {
                    member_vla = true;
                    member_vla_count++;
                    if (member_vla_count == 1) {
                        ZeroCCASTArena *tua = zc_ensure_tu_ast_arena(c);
                        if (tua) member_vla_expr = parse_expr_ast_internal(c, tua);
                    } else
                        diag_report_error_at_token(c,
                            "multiple variable dimensions in a struct member are not supported");
                    dim = 2; /* GCC placeholder for the static layout */
                }
                if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                if (is_flexible) break;
                elem_count *= dim;
                if (ndims < 8) dims[ndims++] = dim;
            }

            bool is_bitfield = false;
            uint8_t bit_width = 0;
            if (c->lex.tokens[c->lex.token_pos].type == TK_COLON) {
                is_bitfield = true;
                if (inner_type.is_atomic) diag_report_error_at_token(c, "bit-field '%s' has atomic type", mname); /* Sprint 981 */
                c->lex.token_pos++;
                int64_t bw = zero_cc_eval_const_expr(c);
                bit_width = (bw > 0) ? (uint8_t)bw : 0;
            }
            /* GNU aligned(N) trailing the member declarator:
             * `short s __attribute__((aligned(2), packed));` */
            {
                size_t probe = 0;
                while (zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) {
                    if (probe > member_align) member_align = probe;
                }
                /* GNU vector_size trailing the member declarator
                 * (Sprint 569): `int v __attribute__((vector_size(16)));` */
                if (member_vec_size == 0 &&
                    zero_cc_parse_vector_attr(c, &c->lex.token_pos, &probe)) {
                    member_vec_size = probe;
                    if (probe > member_align) member_align = probe;
                }
                zero_cc_skip_mode_attr(c);
            }

            if (in_bitfield && !is_bitfield) {
                in_bitfield = false;
            }

            int ptr_sz = zc_target_ptr_size(c);
            size_t base_align = is_ptr ? (size_t)ptr_sz : (inner_type.align > 0 ? inner_type.align : (size_t)ptr_sz);
            size_t base_size = is_ptr ? (size_t)ptr_sz : inner_type.size;
            size_t effective_align = member_align > base_align ? member_align : base_align;
            /* Apply #pragma pack if set */
            if (c->default_pack > 0 && effective_align > (size_t)c->default_pack) {
                effective_align = (size_t)c->default_pack;
            }
            if (effective_align > st.align) st.align = effective_align;

            if (is_union) {
                if (mname[0] != '\0' && struct_member_room(c, &st)) {
                    ZeroCCStructMember *m = &st.members[st.member_count++];
                    snprintf(m->name, sizeof(m->name), "%s", mname);
                    m->offset = 0;
                    m->size = is_bitfield ? base_size : (base_size * elem_count);
                    m->align = effective_align;
                    m->is_flexible = false;
                    m->is_bitfield = is_bitfield;
                    m->bit_offset = 0;
                    m->bit_width = is_bitfield ? bit_width : (uint8_t)(base_size * 8);
                    bool t_signed = !is_enum && (inner_type.tag != TYPE_BOOL && inner_type.tag != TYPE_UINT8 &&
                                                 inner_type.tag != TYPE_UINT16 && inner_type.tag != TYPE_UINT32 &&
                                                 inner_type.tag != TYPE_UINT64);
                    m->is_signed = t_signed;
                    m->is_func_ptr = dcl_is_fnptr;
                    if (is_bitfield) {
                        m->tag = (inner_type.tag == TYPE_BOOL) ? TYPE_BOOL : (t_signed ? TYPE_INT32 : TYPE_UINT32);
                    } else {
                        m->tag = is_ptr ? TYPE_PTR : (is_enum ? TYPE_ENUM : (inner_is_union ? TYPE_UNION : TYPE_STRUCT));
                    }
                    /* A base qualifier on a struct/union/enum member
                     * attaches to the BASE type (C99 6.7.3): `const struct S *p`
                     * is a pointer to const S, so the pointee must carry it
                     * (previously dropped - `t.p = &const_global` REJECTed as
                     * an incompatible assignment, c-torture 20040708-1). */
                    ZeroCCType pt = inner_type;
                    if (is_ptr) {
                        if (st_base_const) pt.is_const = true;
                        if (st_base_volatile) pt.is_volatile = true;
                        if (dcl_ptr_array_type.tag == TYPE_PTR) {
                            m->base = dcl_ptr_array_type.base;
                            m->is_const = dcl_ptr_array_type.is_const;
                            m->is_volatile = dcl_ptr_array_type.is_volatile;
                            m->is_atomic = dcl_ptr_array_type.is_atomic;
                        } else if (dcl_is_fnptr) {
                            /* Function-pointer member: the member's base is
                             * the function's RETURN type - the inner type
                             * wrapped exactly once per STAR CONSUMED BEFORE
                             * the `(*f)` group (that star run is the return
                             * part; the group's own `*` is the fnptr itself,
                             * not a return pointer).  `struct B *(*f)()`
                             * returns `struct B *` (c-torture 20010102-1);
                             * `void (*f)(void)` returns plain `void` - a
                             * fixed single wrap corrupted the latter into
                             * `void *`, breaking compatibility checks and
                             * call typing on fnptr-returning functions. */
                            m->base = zero_cc_type_alloc_base(&pt);
                            zero_cc_member_wrap_ptr_levels(m, ptr_depth);
                            zero_cc_member_attach_fn_params(m, dcl_fnp, dcl_fnp_count,
                                                            dcl_fnp_variadic);
                        } else {
                            m->base = zero_cc_type_alloc_base(&pt);
                        }
                    } else {
                        m->base = zero_cc_type_alloc_base(&inner_type);
                        m->is_const = st_base_const;
                        m->is_volatile = st_base_volatile;
                    }
                    if (!is_ptr && !is_bitfield && (is_array || is_flexible)) {
                        m->tag = TYPE_ARRAY; /* array-of-struct member in union */
                        if (ndims > 1) {
                            ZeroCCType et = inner_type;
                            et = zero_cc_member_nest_array_elem(et, dims, ndims);
                            m->base = zero_cc_type_alloc_base(&et);
                        }
                    }
                    if (is_ptr && (is_array || is_flexible) && !is_bitfield) {
                        /* Array of pointers to struct/union/enum in a union
                         * (`struct S *arr[N]` - and the flexible form
                         * `struct S *tab[]`, c-torture pr16566-3): element is
                         * the pointer type. */
                        ZeroCCType ptelem;
                        memset(&ptelem, 0, sizeof(ptelem));
                        ptelem.tag = TYPE_PTR;
                        ptelem.size = 8;
                        ptelem.align = 8;
                        ptelem.base = m->base;
                        ptelem.is_func_ptr = dcl_is_fnptr;
                        if (dcl_is_fnptr) m->is_func_ptr = false;
                        if (ndims > 1) {
                            ptelem = zero_cc_member_nest_array_elem(ptelem, dims, ndims);
                        }
                        m->tag = TYPE_ARRAY;
                        m->base = zero_cc_type_alloc_base(&ptelem);
                    }
                    if (m->size > max_size) max_size = m->size;
                }
            } else if (is_bitfield) {
                size_t m_offset;
                uint8_t m_bit_off;
                zc_bitfield_place(&bf_bit_pos, base_size, bit_width,
                                  packed_layout, member_align,
                                  &m_offset, &m_bit_off);
                in_bitfield = bit_width > 0;
                current_offset = (bf_bit_pos + 7) / 8;
                if (mname[0] == '\0' &&
                    (c->tgt.isa == ISA_AARCH32 || c->tgt.isa == ISA_AARCH64) &&
                    (member_align > base_align ? member_align : base_align) > bf_unnamed_align)
                    bf_unnamed_align = member_align > base_align ? member_align : base_align;
                if (bit_width > 0 && mname[0] != '\0' && struct_member_room(c, &st)) {
                    ZeroCCStructMember *m = &st.members[st.member_count++];
                    snprintf(m->name, sizeof(m->name), "%s", mname);
                    m->offset = m_offset;
                    m->size = base_size;
                    m->align = effective_align;
                    m->is_flexible = false;
                    m->is_bitfield = true;
                    m->bit_offset = m_bit_off;
                    m->bit_width = bit_width;
                    bool t_signed = !is_enum && (inner_type.tag != TYPE_BOOL && inner_type.tag != TYPE_UINT8 &&
                                                 inner_type.tag != TYPE_UINT16 && inner_type.tag != TYPE_UINT32 &&
                                                 inner_type.tag != TYPE_UINT64);
                    m->is_signed = t_signed;
                    m->tag = (inner_type.tag == TYPE_BOOL) ? TYPE_BOOL : (t_signed ? TYPE_INT32 : TYPE_UINT32);
                }
            } else {
                /* Align offset based on effective_align (already pack-capped) */
                current_offset = (current_offset + effective_align - 1) & ~(effective_align - 1);
                if (mname[0] != '\0' && struct_member_room(c, &st)) {
                    ZeroCCStructMember *m = &st.members[st.member_count++];
                    snprintf(m->name, sizeof(m->name), "%s", mname);
                    m->offset = current_offset;
                    m->size = is_flexible ? 0 : (member_vla ? 0 : (base_size * elem_count));
                    m->align = effective_align;
                    m->is_flexible = is_flexible;
                    m->is_bitfield = false;
                    m->is_func_ptr = dcl_is_fnptr;
                    if (member_vla) {
                        m->is_vla = true;
                        m->vla_dim = member_vla_expr;
                        m->vla_elem_size = base_size * (elem_count / 2);
                    }
                    m->tag = is_ptr ? TYPE_PTR : (is_enum ? TYPE_ENUM : (inner_is_union ? TYPE_UNION : TYPE_STRUCT));
                    /* A base qualifier on a struct/union/enum member attaches
                     * to the base type: `const struct S *p` = pointer to
                     * const S (see the union branch above). */
                    ZeroCCType pt = inner_type;
                    if (is_ptr) {
                        if (st_base_const) pt.is_const = true;
                        if (st_base_volatile) pt.is_volatile = true;
                        if (dcl_ptr_array_type.tag == TYPE_PTR) {
                            m->base = dcl_ptr_array_type.base;
                            m->is_const = dcl_ptr_array_type.is_const;
                            m->is_volatile = dcl_ptr_array_type.is_volatile;
                            m->is_atomic = dcl_ptr_array_type.is_atomic;
                        } else if (dcl_is_fnptr) {
                            /* Function-pointer member: base = the function's
                             * RETURN type - the inner type wrapped once per
                             * pre-group star (see the union branch above). */
                            m->base = zero_cc_type_alloc_base(&pt);
                            zero_cc_member_wrap_ptr_levels(m, ptr_depth);
                            zero_cc_member_attach_fn_params(m, dcl_fnp, dcl_fnp_count,
                                                            dcl_fnp_variadic);
                        } else {
                            m->base = zero_cc_type_alloc_base(&pt);
                        }
                    } else {
                        m->base = zero_cc_type_alloc_base(&inner_type);
                        m->is_const = st_base_const;
                        m->is_volatile = st_base_volatile;
                    }
                    if (!is_ptr && (is_array || is_flexible)) {
                        /* Array of struct/union/enum member (`struct S arr[N]`):
                         * store as TYPE_ARRAY with the element type as base so
                         * `o.arr[i]` resolves. m->base already points to the
                         * element (inner_type); only the tag changes. */
                        m->tag = TYPE_ARRAY;
                        if (ndims > 1) {
                            ZeroCCType et = inner_type;
                            et = zero_cc_member_nest_array_elem(et, dims, ndims);
                            m->base = zero_cc_type_alloc_base(&et);
                        }
                    }
                    if (is_ptr && (is_array || is_flexible) && !is_bitfield) {
                        /* Array of pointers to struct/union/enum
                         * (`struct S *arr[N]`, and the flexible form
                         * `struct S *tab[]` - c-torture pr16566-3): the member
                         * is an array whose element is the pointer type
                         * (c-torture 20020402-3, pr39041).  m->base is the
                         * pointed-to type from the is_ptr branch; wrap it in a
                         * pointer to form the array element, and nest any
                         * further dims. */
                        ZeroCCType ptelem;
                        memset(&ptelem, 0, sizeof(ptelem));
                        ptelem.tag = TYPE_PTR;
                        ptelem.size = 8;
                        ptelem.align = 8;
                        ptelem.base = m->base;
                        ptelem.is_func_ptr = dcl_is_fnptr;
                        if (dcl_is_fnptr) m->is_func_ptr = false;
                        if (ndims > 1) {
                            ptelem = zero_cc_member_nest_array_elem(ptelem, dims, ndims);
                        }
                        m->tag = TYPE_ARRAY;
                        m->base = zero_cc_type_alloc_base(&ptelem);
                    }
                    if (is_ptr && !is_array && !dcl_is_fnptr && ptr_depth > 1) {
                        /* Multi-level pointer member (`struct A **a`): apply
                         * the extra pointer levels (c-torture 20010409-1). */
                        zero_cc_member_wrap_ptr_levels(m, ptr_depth - 1);
                    }
                    if (!is_flexible) {
                        /* A VLA member occupies its 2-element placeholder in
                         * the static layout (GCC); the runtime size is
                         * re-computed from the real dimension. */
                        current_offset += m->size + (member_vla ? 2 * m->vla_elem_size : 0);
                        bf_bit_pos = current_offset * 8;
                    }
                }
            }
            if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
                c->lex.token_pos++;
            } else if (c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                /* Sprint 72: comma declarators of struct/union/enum
                 * members (`struct s5 x, y;`, `struct qhdr *link, *rlink;`;
                 * c-torture 20011229-1, 920428-2).  Each declarator keeps
                 * the member's base type; its own star run decides
                 * pointer-ness (C99 6.7.5). */
                while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                    c->lex.token_pos++;
                    int cptr = 0;
                    while (c->lex.token_pos < c->lex.token_count &&
                           (c->lex.tokens[c->lex.token_pos].type == TK_STAR ||
                            c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                            c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE)) {
                        if (c->lex.tokens[c->lex.token_pos].type == TK_STAR) cptr++;
                        c->lex.token_pos++;
                    }
                    if (c->lex.token_pos >= c->lex.token_count ||
                        (c->lex.tokens[c->lex.token_pos].type != TK_IDENT &&
                         c->lex.tokens[c->lex.token_pos].type != TK_COLON)) {
                        while (c->lex.token_pos < c->lex.token_count &&
                               c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                        if (c->lex.token_pos < c->lex.token_count) c->lex.token_pos++;
                        break;
                    }
                    char cname[128] = "";
                    if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                        snprintf(cname, sizeof(cname), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                        c->lex.token_pos++;
                    }
                    /* Array suffixes on the comma declarator: take the
                     * first declarator's dimensions (the common case is
                     * no arrays at all). */
                    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                        c->lex.token_pos++;
                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACKET) {
                            while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACKET) c->lex.token_pos++;
                        }
                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                    }
                    /* Sprint 450: comma-declarator bit-field
                     * (`enum E e:2, f:3;`) - previously the width was
                     * never parsed and the declaration errored. */
                    bool c_is_bf = false;
                    uint8_t c_bw = 0;
                    if (c->lex.token_pos < c->lex.token_count &&
                        c->lex.tokens[c->lex.token_pos].type == TK_COLON) {
                        c_is_bf = true;
                        if (inner_type.is_atomic) diag_report_error_at_token(c, "bit-field '%s' has atomic type", cname);
                        c->lex.token_pos++;
                        int64_t bw = zero_cc_eval_const_expr(c);
                        c_bw = (bw > 0) ? (uint8_t)bw : 0;
                    }
                    bool c_ptr = (cptr > 0) || dcl_is_fnptr;
                    size_t c_align = c_ptr ? 8 : effective_align;
                    size_t c_size = c_ptr ? 8 : base_size;
                    if (!c_ptr && is_array) c_size *= elem_count;
                    if (c_is_bf && !c_ptr && !is_union) {
                        size_t m_offset;
                        uint8_t m_bit_off;
                        zc_bitfield_place(&bf_bit_pos, base_size, c_bw,
                                          packed_layout, member_align,
                                          &m_offset, &m_bit_off);
                        in_bitfield = c_bw > 0;
                        current_offset = (bf_bit_pos + 7) / 8;
                        if (cname[0] == '\0' &&
                            (c->tgt.isa == ISA_AARCH32 || c->tgt.isa == ISA_AARCH64) &&
                            (member_align > base_align ? member_align : base_align) > bf_unnamed_align)
                            bf_unnamed_align = member_align > base_align ? member_align : base_align;
                        if (c_bw > 0 && cname[0] != '\0' && struct_member_room(c, &st)) {
                            ZeroCCStructMember *m = &st.members[st.member_count++];
                            snprintf(m->name, sizeof(m->name), "%s", cname);
                            m->offset = m_offset;
                            m->size = base_size;
                            m->align = effective_align;
                            m->is_flexible = false;
                            m->is_bitfield = true;
                            m->bit_offset = m_bit_off;
                            m->bit_width = c_bw;
                            bool t_signed = !is_enum && (inner_type.tag != TYPE_BOOL && inner_type.tag != TYPE_UINT8 &&
                                                         inner_type.tag != TYPE_UINT16 && inner_type.tag != TYPE_UINT32 &&
                                                         inner_type.tag != TYPE_UINT64);
                            m->is_signed = t_signed;
                            m->tag = (inner_type.tag == TYPE_BOOL) ? TYPE_BOOL : (t_signed ? TYPE_INT32 : TYPE_UINT32);
                        }
                    } else if (is_union) {
                        if (struct_member_room(c, &st)) {
                            ZeroCCStructMember *m = &st.members[st.member_count++];
                            snprintf(m->name, sizeof(m->name), "%s", cname);
                            m->offset = 0;
                            m->size = c_size;
                            m->align = c_align;
                            m->is_flexible = false;
                            m->is_bitfield = false;
                            m->is_signed = true;
                            m->tag = c_ptr ? TYPE_PTR : (is_enum ? TYPE_ENUM : (inner_is_union ? TYPE_UNION : TYPE_STRUCT));
                            m->base = zero_cc_type_alloc_base(&inner_type);
                            if (m->size > max_size) max_size = m->size;
                        }
                    } else {
                        current_offset = (current_offset + c_align - 1) & ~(c_align - 1);
                        if (struct_member_room(c, &st)) {
                            ZeroCCStructMember *m = &st.members[st.member_count++];
                            snprintf(m->name, sizeof(m->name), "%s", cname);
                            m->offset = current_offset;
                            m->size = c_size;
                            m->align = c_align;
                            m->is_flexible = false;
                            m->is_bitfield = false;
                            m->tag = c_ptr ? TYPE_PTR : (is_enum ? TYPE_ENUM : (inner_is_union ? TYPE_UNION : TYPE_STRUCT));
                            m->base = zero_cc_type_alloc_base(&inner_type);
                            if (!c_ptr && is_array) m->tag = TYPE_ARRAY;
                            current_offset += c_size;
                            bf_bit_pos = current_offset * 8;
                        }
                    }
                }
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
            }
            continue;
            }
        }

        size_t member_spec_start = c->lex.token_pos;
        bool member_is_const = false;
        bool member_is_volatile = false;
        bool member_is_atomic = false;
        while (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
               c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
               c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT) {
            if (c->lex.tokens[c->lex.token_pos].type == TK_CONST) member_is_const = true;
            if (c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) member_is_volatile = true;
            c->lex.token_pos++;
        }
        /* C99 6.7.2.3 prefix complex member: `_Complex double a;` /
         * `__complex__ float f;` - the specifier only counts when a type
         * follows (an identifier member merely named `_Complex` is valid). */
        bool member_is_complex = false;
        if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
            c->lex.token_pos + 1 < c->lex.token_count &&
            zero_cc_tok_is_complex_spec(c->lex.tokens[c->lex.token_pos].str_val) &&
            zero_cc_tok_is_type_start(c, c->lex.token_pos + 1)) {
            c->lex.token_pos++;
            member_is_complex = true;
        }
        mt = c->lex.tokens[c->lex.token_pos].type;

        if (mt == TK_IDENT || mt == TK_INT || mt == TK_CHAR || mt == TK_VOID ||
            mt == TK_FLOAT_KW || mt == TK_DOUBLE_KW || mt == TK_BOOL_KW ||
            mt == TK_SIGNED || mt == TK_UNSIGNED || mt == TK_SHORT || mt == TK_LONG || mt == TK_ATOMIC ||
            mt == TK_TYPEOF || mt == TK_TYPEOF_UNQUAL) {
            bool is_unsigned = (mt == TK_UNSIGNED || mt == TK_BOOL_KW);
            bool member_is_long_double = false;
            bool member_is_long_long = false;
            bool member_is_float128 = false;
            int member_decimal = 0; /* 32/64/128 for _Decimal members */
            bool member_is_func_ptr = false;
            /* Pointee prototype for a fnptr member (parsed in the scan
             * below, attached to m->base at finalization). */
            ZeroCCType *member_fnp = NULL;
            size_t member_fnp_count = 0;
            bool member_fnp_variadic = false;
            int member_int128_kind = 0; /* zc_name_int128_kind(): 1 signed, 2 __uint128_t */
            char type_ident[128] = "";
            if (mt == TK_IDENT) {
                snprintf(type_ident, sizeof(type_ident), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                /* GNU __float128 member (Sprint 112). */
                if (strcmp(type_ident, "__float128") == 0) member_is_float128 = true;
                /* A typedef of __float128 (`typedef __float128 q_t; q_t v;`)
                 * carries the flag on the resolved type, not the name. */
                if (!member_is_float128) {
                    ZeroCCType *tdq = zero_cc_find_typedef(c, type_ident);
                    if (tdq && tdq->is_float128) member_is_float128 = true;
                }
                /* Preserve long-double and atomic flags on a typedef base. */
                {
                    ZeroCCType *tdq = zero_cc_find_typedef(c, type_ident);
                    if (tdq && tdq->is_long_double) member_is_long_double = true;
                    if (tdq && tdq->is_atomic) member_is_atomic = true;
                }
                /* C23 _Decimal32/64/128 member, by spelling or typedef. */
                if (strcmp(type_ident, "_Decimal32") == 0) member_decimal = 32;
                else if (strcmp(type_ident, "_Decimal64") == 0) member_decimal = 64;
                else if (strcmp(type_ident, "_Decimal128") == 0) member_decimal = 128;
                else {
                    ZeroCCType *tdq = zero_cc_find_typedef(c, type_ident);
                    if (tdq) member_decimal = tdq->dec_width;
                }
                /* GNU __int128 / __uint128_t member (Sprint 113): 16-byte
                 * scalar; __uint128_t is always unsigned. */
                member_int128_kind = zc_name_int128_kind(type_ident);
                if (!member_int128_kind) {
                    /* A typedef of __int128 (`typedef unsigned __int128
                     * u128; u128 v;`) carries the kind on the resolved
                     * type, not the name - without this the member fell
                     * into the generic named-type branch below and was
                     * recorded as TYPE_STRUCT, so tag-keyed consumers
                     * (brace initializers among them) treated it as an
                     * aggregate and dropped its high half. */
                    ZeroCCType *tdq = zero_cc_find_typedef(c, type_ident);
                    if (tdq && tdq->tag == TYPE_UINT128) member_int128_kind = 2;
                    else if (tdq && tdq->tag == TYPE_INT128) member_int128_kind = 1;
                }
                if (member_int128_kind == 2) is_unsigned = true;
            }
            /* `_Atomic _Complex double z;` member (Sprint 522). */
            if (mt == TK_ATOMIC && c->lex.token_pos + 2 < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos + 1].type == TK_IDENT &&
                zero_cc_tok_is_complex_spec(c->lex.tokens[c->lex.token_pos + 1].str_val)) {
                member_is_atomic = true;
                member_is_complex = true;
                c->lex.token_pos += 2; /* _Atomic _Complex */
                mt = c->lex.tokens[c->lex.token_pos].type;
            }
            bool mt_consumed = false;
            if (mt == TK_ATOMIC) {
                member_is_atomic = true;
                mt_consumed = true; /* branch consumes _Atomic + base */
                c->lex.token_pos++;
                if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                    c->lex.token_pos++;
                    if (c->lex.tokens[c->lex.token_pos].type == TK_INT) { mt = TK_INT; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_CHAR) { mt = TK_CHAR; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_VOID) { mt = TK_VOID; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_FLOAT_KW) { mt = TK_FLOAT_KW; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_DOUBLE_KW) { mt = TK_DOUBLE_KW; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_BOOL_KW) { mt = TK_BOOL_KW; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_SHORT) { mt = TK_SHORT; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_LONG) { mt = TK_LONG; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_SIGNED) { mt = TK_SIGNED; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED) { mt = TK_UNSIGNED; is_unsigned = true; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                        snprintf(type_ident, sizeof(type_ident), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                        mt = TK_IDENT; c->lex.token_pos++;
                    }
                    else { mt = TK_INT; }
                    if (c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) c->lex.token_pos++;
                } else {
                    if (c->lex.tokens[c->lex.token_pos].type == TK_INT) { mt = TK_INT; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_CHAR) { mt = TK_CHAR; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_VOID) { mt = TK_VOID; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_FLOAT_KW) { mt = TK_FLOAT_KW; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_DOUBLE_KW) { mt = TK_DOUBLE_KW; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_BOOL_KW) { mt = TK_BOOL_KW; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_SHORT) { mt = TK_SHORT; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_LONG) { mt = TK_LONG; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_SIGNED) { mt = TK_SIGNED; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED) { mt = TK_UNSIGNED; is_unsigned = true; c->lex.token_pos++; }
                    else if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                        snprintf(type_ident, sizeof(type_ident), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                        mt = TK_IDENT; c->lex.token_pos++;
                    }
                    else { mt = TK_INT; }
                }
            }
            bool member_signed_kw = (mt == TK_SIGNED);
            /* _Atomic branch consumed the base; again would eat the name. */
            if (!mt_consumed) c->lex.token_pos++;
            /* C99 6.7.2.3 suffix complex member: `double _Complex a;` /
             * `float __complex__ f;` - the specifier directly follows the
             * base type name. */
            if (!member_is_complex && c->lex.token_pos < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                zero_cc_tok_is_complex_spec(c->lex.tokens[c->lex.token_pos].str_val)) {
                c->lex.token_pos++;
                member_is_complex = true;
            }
            ZeroCCType typeof_type;
            memset(&typeof_type, 0, sizeof(typeof_type));
            bool is_typeof = false;
            if (mt == TK_TYPEOF || mt == TK_TYPEOF_UNQUAL) {
                is_typeof = true;
                bool unqual = (mt == TK_TYPEOF_UNQUAL);
                if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                    c->lex.token_pos++;
                    if (zero_cc_tok_is_type_start(c, c->lex.token_pos)) {
                        typeof_type = zero_cc_parse_type_name_at_pos(c, &c->lex.token_pos);
                    } else {
                        typeof_type = zero_cc_type_of_comma(c, &c->lex.token_pos);
                    }
                    if (c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
                        c->lex.token_pos++;
                    }
                }
                if (unqual) {
                    typeof_type.is_const = false;
                    typeof_type.is_volatile = false;
                    typeof_type.is_restrict = false;
                    typeof_type.is_atomic = false;
                }
            }
            if (mt == TK_UNSIGNED || mt == TK_SIGNED) {
                is_unsigned = (mt == TK_UNSIGNED);
                if (c->lex.tokens[c->lex.token_pos].type == TK_INT) { mt = TK_INT; c->lex.token_pos++; }
                else if (c->lex.tokens[c->lex.token_pos].type == TK_CHAR) { mt = TK_CHAR; c->lex.token_pos++; }
                else if (c->lex.tokens[c->lex.token_pos].type == TK_SHORT) {
                    mt = TK_SHORT;
                    c->lex.token_pos++;
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_INT) c->lex.token_pos++;
                }
                else if (c->lex.tokens[c->lex.token_pos].type == TK_LONG) {
                    mt = TK_LONG;
                    c->lex.token_pos++;
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LONG) {
                        c->lex.token_pos++;
                        member_is_long_long = true;
                    }
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_INT) c->lex.token_pos++;
                }
                else if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                         zc_name_int128_kind(c->lex.tokens[c->lex.token_pos].str_val)) {
                    /* `unsigned __int128` / `signed __int128` member. */
                    snprintf(type_ident, sizeof(type_ident), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                    member_int128_kind = zc_name_int128_kind(c->lex.tokens[c->lex.token_pos].str_val);
                    if (member_int128_kind == 2) is_unsigned = true;
                    mt = TK_IDENT;
                    c->lex.token_pos++;
                }
                else { mt = TK_INT; }
            } else if (mt == TK_LONG) {
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LONG) {
                    c->lex.token_pos++;
                    member_is_long_long = true;
                }
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_DOUBLE_KW) {
                    /* `long double` member: 16-byte object, value in low 8B
                     * (c-torture execute/ieee/copysign1/2). */
                    member_is_long_double = true;
                    c->lex.token_pos++;
                }
                if (c->lex.token_pos < c->lex.token_count && (c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED || c->lex.tokens[c->lex.token_pos].type == TK_SIGNED)) {
                    is_unsigned = (c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED);
                    c->lex.token_pos++;
                }
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_INT) c->lex.token_pos++;
            } else if (mt == TK_SHORT) {
                if (c->lex.token_pos < c->lex.token_count && (c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED || c->lex.tokens[c->lex.token_pos].type == TK_SIGNED)) {
                    is_unsigned = (c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED);
                    c->lex.token_pos++;
                }
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_INT) c->lex.token_pos++;
            }
            while (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                   c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
                   c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT ||
                   c->lex.tokens[c->lex.token_pos].type == TK_ATOMIC) {
                if (c->lex.tokens[c->lex.token_pos].type == TK_CONST) member_is_const = true;
                if (c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) member_is_volatile = true;
                if (c->lex.tokens[c->lex.token_pos].type == TK_ATOMIC) member_is_atomic = true;
                c->lex.token_pos++;
            }
            /* GNU aligned(N) after the base type: `int __attribute__((aligned(8))) a;`
             * (preprocessor marker __zc_aligned__(N); c-torture execute/pr23467). */
            {
                size_t probe = 0;
                while (zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) {
                    if (probe > member_align) member_align = probe;
                }
                zero_cc_skip_mode_attr(c);
            }
            size_t member_ptr_start = c->lex.token_pos;
            int ptr_depth = 0;
            unsigned member_ptr_quals = zc_member_parse_ptr_run(c, &ptr_depth);
            bool is_ptr = ptr_depth > 0;
            size_t base_align = 8, base_size = 8;
            if (is_typeof) {
                base_align = typeof_type.align > 0 ? typeof_type.align : 8;
                base_size = typeof_type.size;
            } else if (mt == TK_CHAR || mt == TK_BOOL_KW) { base_align = 1; base_size = 1; }
            else if (mt == TK_SHORT) { base_align = 2; base_size = 2; }
            else if (mt == TK_INT || mt == TK_FLOAT_KW) { base_align = 4; base_size = 4; }
            else if (member_is_long_double) { base_align = zc_long_double_is_double(c) ? 8 : 16; base_size = base_align; }
            else if (mt == TK_LONG) {
                if (member_is_long_long || !zc_target_is_32bit(c)) {
                    base_align = 8; base_size = 8;
                } else {
                    base_align = 4; base_size = 4;
                }
            }
            else if (mt == TK_DOUBLE_KW || mt == TK_VOID) { base_align = 8; base_size = 8; }
            else if (mt == TK_IDENT) {
                if (member_is_float128) { base_align = 16; base_size = 16; }
                if (member_decimal) {
                    base_align = member_decimal == 128 ? 16 : member_decimal == 64 ? 8 : 4;
                    base_size = base_align;
                }
                if (member_int128_kind) { base_align = 16; base_size = 16; }
                ZeroCCType *td = zero_cc_find_typedef(c, type_ident);
                if (!td) td = zero_cc_find_struct(c, type_ident);
                if (td) {
                    base_align = td->align > 0 ? td->align : 8;
                    base_size = td->size;
                }
            }
            /* C99 6.7.2.3: _Complex T is a two-part object of element type T
             * (GCC: sizeof(_Complex double) == 16, align 8; float: 8, align 4).
             * Valid for ANY real scalar element (integer or float) - the
             * int/long/short/char/bool forms were missing here, so a
             * `__complex__ int` member stayed a plain 4-byte int and
             * `__real__ u.ci` REJECTed as "applied to a non-complex value"
             * (c-torture compile/pr42196-1..4).  The pointer/array forms
             * keep the pointer or array of complex element. */
            if (member_is_complex && member_decimal) {
                diag_report_error_at_token(c, "both 'complex' and '_Decimal%d' in declaration specifiers", member_decimal);
            }
            /* Sprint 753: identifier-spelled complex elements
             * (_Float16/__bf16/_Float32/64) count as cx scalars too. */
            ZeroCCType *ctd = mt == TK_IDENT ? zero_cc_find_typedef(c, type_ident) : NULL;
            bool member_cx_ident = mt == TK_IDENT &&
                (!strcmp(type_ident, "_Float16") || !strcmp(type_ident, "__bf16") ||
                 !strcmp(type_ident, "_Float32") || !strcmp(type_ident, "_Float64") ||
                 (ctd && (ctd->is_half || ctd->is_bf16)));
            bool member_cx_scalar = member_is_complex && !is_ptr &&
                (mt == TK_DOUBLE_KW || mt == TK_FLOAT_KW || mt == TK_INT ||
                 mt == TK_SIGNED || mt == TK_UNSIGNED || mt == TK_SHORT ||
                 mt == TK_CHAR || mt == TK_BOOL_KW || mt == TK_LONG ||
                 member_cx_ident);
            size_t pointee_size = base_size, pointee_align = base_align;
            if (is_ptr) {
                base_align = base_size = (size_t)zc_target_ptr_size(c);
            }
            if (member_cx_scalar) { base_size *= 2; }
            /* Sprint 524: _Atomic _Complex member aligns to the whole
             * object (capped 16), plain complex to the element. */
            if (member_is_atomic && member_is_complex && !is_ptr) {
                size_t cxsz = member_cx_scalar ? base_size : base_size * 2;
                size_t cxa = cxsz > 16 ? 16 : cxsz;
                if (cxa > base_align) base_align = cxa;
            }
            size_t effective_align = member_align > base_align ? member_align : base_align;
            if (c->default_pack > 0 && effective_align > (size_t)c->default_pack) effective_align = (size_t)c->default_pack;
            if (effective_align > st.align) st.align = effective_align;

            char mname[128] = "";
            /* Function-pointer member: `type (*name)(params);` - and nested
             * chains `type (*(*name)(p1))(p2)` (pointer to a function
             * RETURNING a function pointer - C99 6.7.5/6.7.6; sqlite3_vfs
             * .xDlSym). The whole chain is ONE outer `(* ... )` group whose
             * content is a name or a further nested group, followed by the
             * pointee's `(params)`. Each `*` inside is one fnptr level
             * used for the finalization wraps.
             * (previously the `(` after the `*` star was never handled and
             * the member loop spun forever on it). The declarator is
             * consumed here; the member uses the target pointer layout. */
            /* Sprint 531: `int (*fp[2])(void)` dims sit in-group. */
            size_t fnptr_dims[8] = {0};
            int fnptr_ndims = 0;
            ZeroCCType ptr_array_type = {0};
            int star_count = 0;
            size_t flat_star_start = SIZE_MAX;
            int star_group_depth[8] = {1, 1, 1, 1, 1, 1, 1, 1};
            /* Per-level pointee prototypes for NESTED fnptr chains
             * (`void (*(*f)(A))(B)`): level_fnp[k] = the k-th innermost
             * function's parameter list. The deepest function's list sits
             * at the next inner group depth, the outer's is parsed
             * after the group (member_fnp). */
            ZeroCCType *level_fnp[9] = {0};
            size_t level_fnp_n[9] = {0};
            bool level_fnp_var[9] = {0};
            if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN &&
                c->lex.token_pos + 1 < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos + 1].type == TK_STAR) {
                size_t paren_start = c->lex.token_pos;
                member_is_func_ptr = true;
                member_ptr_quals = 0; /* Prefix stars belong to the return type. */
                c->lex.token_pos++; /* ( */
                int group_depth = 1;
                int list_depth = 0;
                int list_pos[9] = {-1, -1, -1, -1, -1, -1, -1, -1, -1};
                while (group_depth > 0 && c->lex.token_pos < c->lex.token_count) {
                    ZeroCCTokType t = c->lex.tokens[c->lex.token_pos].type;
                    if (t == TK_STAR && list_depth == 0) {
                        if (star_count < 8) star_group_depth[star_count] = group_depth;
                        star_count++;
                    }
                    if (t == TK_IDENT && mname[0] == '\0') {
                        snprintf(mname, sizeof(mname), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                    }
                    /* Parameter-list qualifiers belong to their own types. */
                    if (list_depth == 0 && t == TK_CONST) member_ptr_quals |= ZC_MEMBER_CONST;
                    if (list_depth == 0 && t == TK_VOLATILE) member_ptr_quals |= ZC_MEMBER_VOLATILE;
                    if (t == TK_LBRACKET && list_depth == 0 && group_depth == 1 &&
                        fnptr_ndims < 8) {
                        size_t save = c->lex.token_pos;
                        c->lex.token_pos++;
                        int64_t dim = 0;
                        if (c->lex.token_pos < c->lex.token_count &&
                            c->lex.tokens[c->lex.token_pos].type != TK_RBRACKET &&
                            zc_typedef_dim_is_const(c, c->lex.token_pos)) {
                            dim = zero_cc_eval_const_expr(c);
                        }
                        fnptr_dims[fnptr_ndims++] = dim > 0 ? (size_t)dim : 0;
                        c->lex.token_pos = save;
                    }
                    if (t == TK_LPAREN) {
                        /* `(*` opens a nested fnptr group; a bare `(` is a
                         * pointee's parameter list (stars inside it are
                         * parameter pointers, not fnptr levels). */
                        bool is_group = (c->lex.token_pos + 1 < c->lex.token_count &&
                                         c->lex.tokens[c->lex.token_pos + 1].type == TK_STAR);
                        if (is_group) {
                            group_depth++;
                        } else {
                            list_depth++;
                            if (list_depth == 1 && group_depth < 9) {
                                list_pos[group_depth] = (int)c->lex.token_pos;
                            }
                        }
                    } else if (t == TK_RPAREN) {
                        if (list_depth > 0) list_depth--;
                        else group_depth--;
                    }
                    if (group_depth > 0) c->lex.token_pos++;
                }
                if (star_count > 0 && star_count <= 8 && star_group_depth[star_count - 1] == 1) {
                    flat_star_start = paren_start + 1;
                    member_ptr_quals = zc_member_fnptr_outer_quals(c, flat_star_start, star_count);
                }
                c->lex.token_pos++; /* outer ) */
                /* A suffix [N] here belongs to the pointee, not the member. */
                if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                    ZeroCCASTArena *arena = zc_ensure_tu_ast_arena(c);
                    ZeroCCType elem = is_typeof ? typeof_type :
                        (mt == TK_IDENT || mt == TK_VOID || mt == TK_BOOL_KW)
                        ? zero_cc_resolve_base_type(c, mt, type_ident)
                        : zc_parse_basic_type_spec(c, &member_spec_start);
                    elem.is_const |= member_is_const;
                    elem.is_volatile |= member_is_volatile;
                    elem.is_atomic |= member_is_atomic;
                    size_t pos = member_ptr_start;
                    for (int i = 0; i < ptr_depth; i++) elem = zc_member_qualified_ptr(c, &pos, &elem);
                    zc_parse_member_pointee_array(c, arena, paren_start, elem, &ptr_array_type);
                    member_is_func_ptr = false;
                }
                /* Pointee's parameter list: PARSE it (abstract declarators)
                 * so the fnptr member carries its prototype - a struct
                 * reconstructed by zero_cc_type_to_typeinfo (cast bases,
                 * compound literals) rebuilds the field's function type
                 * from m->base->fn_params. (previously skipped - member
                 * fnptrs had no recorded params). */
                if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                    zc_parse_member_fn_params(c, &member_fnp, &member_fnp_count,
                                              &member_fnp_variadic);
                }
                /* Inner groups' lists (re-parse from the recorded positions;
                 * level_fnp is keyed by the list's GROUP DEPTH: a list seen
                 * while scanning group-depth G belongs to the function formed
                 * by the group at depth G). */
                for (int G = 2; G < 9; G++) {
                    if (list_pos[G] >= 0) {
                        size_t save = c->lex.token_pos;
                        c->lex.token_pos = (size_t)list_pos[G];
                        zc_parse_member_fn_params(c, &level_fnp[G], &level_fnp_n[G],
                                                  &level_fnp_var[G]);
                        c->lex.token_pos = save;
                    }
                }
                is_ptr = true;
                base_size = ptr_array_type.tag == TYPE_PTR ? ptr_array_type.size
                            : (size_t)zc_target_ptr_size(c);
                base_align = base_size;
                effective_align = member_align > base_align ? member_align : base_align;
                if (c->default_pack > 0 && effective_align > (size_t)c->default_pack) effective_align = (size_t)c->default_pack;
                if (effective_align > st.align) st.align = effective_align;
            } else if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                snprintf(mname, sizeof(mname), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                c->lex.token_pos++;
                skip_c23_attributes(c);
            }

            size_t elem_count = 1;
            size_t dims[8] = {0};
            int ndims = 0;
            bool is_flexible = false;
            bool is_array = false;
            if (fnptr_ndims > 0) {
                is_array = true;
                for (int di = 0; di < fnptr_ndims; di++) {
                    dims[ndims++] = fnptr_dims[di];
                    elem_count *= fnptr_dims[di] ? fnptr_dims[di] : 1;
                    if (fnptr_dims[di] == 0) is_flexible = true;
                }
            }
            /* GNU variably-modified member (`char b[argc];`): the dimension
             * is a runtime expression parsed into the TU arena. At most one
             * runtime dimension per member. */
            bool member_vla = false;
            size_t member_vla_expr = 0;
            int member_vla_count = 0;
            /* Multi-dimensional arrays: T a[d1][d2]... (C99 6.7.2.1).
             * Dimensions are constant expressions (6.7.2.1p3):
             * `char buf[72*1024*1024];` is evaluated, not a bare NUM. */
            while (c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                is_array = true;
                c->lex.token_pos++;
                size_t dim = 1;
                if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) {
                    /* Flexible array member: empty brackets [] (C99 6.7.2.1p18) */
                    is_flexible = true;
                    dim = 0;
                } else if (zc_typedef_dim_is_const(c, c->lex.token_pos)) {
                    int64_t cd = zero_cc_eval_const_expr(c);
                    if (cd >= 0) { dim = (size_t)cd; if (cd == 0) is_flexible = true; }
                } else if (is_union) {
                    diag_report_error_at_token(c,
                        "union member with variably-modified type is not supported");
                    member_vla_count = 2; /* suppress later handling */
                    c->lex.token_pos++;
                    dim = 1;
                } else {
                    member_vla = true;
                    member_vla_count++;
                    if (member_vla_count == 1) {
                        ZeroCCASTArena *tua = zc_ensure_tu_ast_arena(c);
                        if (tua) member_vla_expr = parse_expr_ast_internal(c, tua);
                    } else
                        diag_report_error_at_token(c,
                            "multiple variable dimensions in a struct member are not supported");
                    dim = 2; /* GCC placeholder for the static layout */
                }
                if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                if (is_flexible) break;
                elem_count *= dim;
                if (ndims < 8) dims[ndims++] = dim;
            }

            bool is_bitfield = false;
            uint8_t bit_width = 0;
            if (c->lex.tokens[c->lex.token_pos].type == TK_COLON) {
                is_bitfield = true;
                if (member_is_atomic) diag_report_error_at_token(c, "bit-field '%s' has atomic type", mname); /* Sprint 981 */
                c->lex.token_pos++;
                int64_t bw = zero_cc_eval_const_expr(c);
                bit_width = (bw > 0) ? (uint8_t)bw : 0;
            }
            /* GNU aligned(N) trailing the member declarator:
             * `short s __attribute__((aligned(2), packed));` */
            {
                size_t probe = 0;
                while (zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) {
                    if (probe > member_align) member_align = probe;
                }
                if (member_vec_size == 0 &&
                    zero_cc_parse_vector_attr(c, &c->lex.token_pos, &probe)) {
                    member_vec_size = probe;
                    if (probe > member_align) member_align = probe;
                }
                zero_cc_skip_mode_attr(c);
            }
            /* Sprint 450: trailing aligned(N) is parsed after
             * effective_align was computed from the base type, so
             * recompute it (and the struct alignment) here - otherwise
             * `unsigned a:3 __attribute__((aligned(8)))` neither
             * aligned the container nor raised the struct alignment. */
            effective_align = member_align > base_align ? member_align : base_align;
            if (c->default_pack > 0 && effective_align > (size_t)c->default_pack) effective_align = (size_t)c->default_pack;
            if (effective_align > st.align) st.align = effective_align;

            if (is_union) {
                if (struct_member_room(c, &st) && mname[0] != '\0') {
                    ZeroCCStructMember *m = &st.members[st.member_count++];
                    snprintf(m->name, sizeof(m->name), "%s", mname);
                    m->offset = 0;
                    m->size = is_bitfield ? base_size : (base_size * elem_count);
                    m->align = effective_align;
                    m->is_flexible = false;
                    m->is_bitfield = is_bitfield;
                    m->bit_offset = 0;
                    m->bit_width = is_bitfield ? bit_width : (uint8_t)(base_size * 8);
                    m->is_signed = !is_unsigned;
                    m->is_const = is_ptr ? ((member_ptr_quals & ZC_MEMBER_CONST) != 0) : member_is_const;
                    m->is_volatile = is_ptr ? ((member_ptr_quals & ZC_MEMBER_VOLATILE) != 0) : member_is_volatile;
                    m->is_atomic = is_ptr ? ((member_ptr_quals & ZC_MEMBER_ATOMIC) != 0) : member_is_atomic;
                        m->is_atomic_pointee = is_ptr && member_is_atomic && !((member_ptr_quals & ZC_MEMBER_ATOMIC) != 0);
                        m->is_restrict = is_ptr && ((member_ptr_quals & ZC_MEMBER_RESTRICT) != 0);
                    m->is_complex = member_cx_scalar;
                    m->is_long_double = member_is_long_double && !is_ptr;
                    m->is_func_ptr = member_is_func_ptr;
                    if (is_bitfield) {
                        zero_cc_setup_bitfield_type(c, m, mt, type_ident, is_unsigned, member_signed_kw);
                    } else if (is_typeof) {
                        m->tag = typeof_type.tag;
                        if (typeof_type.base) m->base = zero_cc_type_alloc_base(typeof_type.base);
                    }
                    else if (mt == TK_CHAR && !is_unsigned && !member_signed_kw) {
                        m->tag = zc_plain_char_unsigned(c) ? TYPE_UINT8 : TYPE_INT8;
                        m->is_signed = !zc_plain_char_unsigned(c);
                        m->is_plain_char = true;
                    }
                    else if (mt == TK_BOOL_KW) m->tag = TYPE_BOOL;
                    else if (mt == TK_CHAR) m->tag = is_unsigned ? TYPE_UINT8 : TYPE_INT8;
                    else if (mt == TK_SHORT) m->tag = is_unsigned ? TYPE_UINT16 : TYPE_INT16;
                    else if (mt == TK_FLOAT_KW) m->tag = TYPE_FLOAT;
                    else if (mt == TK_INT) m->tag = is_unsigned ? TYPE_UINT32 : TYPE_INT32;
                    else if (mt == TK_DOUBLE_KW) m->tag = TYPE_DOUBLE;
                    else if (mt == TK_LONG || mt == TK_VOID) {
                        if (mt == TK_VOID) m->tag = TYPE_INT64;
                        else if (member_is_long_double) m->tag = TYPE_DOUBLE;
                        else if (member_is_long_long || !zc_target_is_32bit(c)) {
                            m->tag = is_unsigned ? TYPE_UINT64 : TYPE_INT64;
                        } else {
                            m->tag = is_unsigned ? TYPE_UINT32 : TYPE_INT32;
                        }
                    }
                    else if (mt == TK_IDENT && member_is_float128) { m->tag = TYPE_DOUBLE; m->is_float128 = true; }
                    else if (mt == TK_IDENT && member_is_long_double) m->tag = TYPE_DOUBLE;
                    else if (mt == TK_IDENT && member_decimal) {
                        m->tag = member_decimal == 32 ? TYPE_FLOAT : TYPE_DOUBLE;
                        m->is_decimal = true;
                        m->dec_width = (uint8_t)member_decimal;
                    }
                    else if (mt == TK_IDENT && member_int128_kind) {
                        m->tag = (member_int128_kind == 2 || is_unsigned) ? TYPE_UINT128 : TYPE_INT128;
                    }
                    else if (mt == TK_IDENT) {
                        ZeroCCType *td = zero_cc_find_typedef(c, type_ident);
                        if (!td) td = zero_cc_find_struct(c, type_ident);
                        if (td && td->tag == TYPE_UNION) m->tag = TYPE_UNION;
                        else m->tag = TYPE_STRUCT;
                        if (td && td->is_half && !is_ptr) { m->tag = TYPE_UINT16; m->is_half = true; }
                        if (td && td->is_bf16 && !is_ptr) { m->tag = TYPE_UINT16; m->is_bf16 = true; }
                        /* By-value member: base = the struct itself. Pointer
                         * member (`t *p`): base = the pointee (C5) so the
                         * named struct's fields are available. */
                        if (td) {
                            {
                            ZeroCCType pt = *td;
                            /* Leading qualifier attaches to the base type:
                             * `const T *p` = pointer to const T (c-torture
                             * 20040708-1, 961004-1). */
                            if (is_ptr) {
                                if (member_is_const) pt.is_const = true;
                                if (member_is_volatile) pt.is_volatile = true;
                            } else {
                                m->is_const = member_is_const;
                                m->is_volatile = member_is_volatile;
                            }
                            m->base = zero_cc_type_alloc_base(&pt);
                        }
                        }
                    }
                    else m->tag = TYPE_INT32;
                    if (is_ptr) {
                        if (!m->base) {
                            ZeroCCType dummy = zc_member_pointee(m, mt, pointee_size, pointee_align,
                                                                 member_is_const, member_is_volatile, member_is_long_double && !zc_long_double_is_double(c));
                            if (member_is_complex &&
                                (mt == TK_DOUBLE_KW || mt == TK_FLOAT_KW ||
                                 mt == TK_INT || mt == TK_SIGNED ||
                                 mt == TK_UNSIGNED || mt == TK_SHORT ||
                                 mt == TK_CHAR || mt == TK_BOOL_KW ||
                                 mt == TK_LONG)) {
                                /* pointee = the complex object: element size x2 */
                                size_t cx_elem = (mt == TK_DOUBLE_KW || mt == TK_LONG) ? 8 :
                                                 (mt == TK_INT || mt == TK_SIGNED ||
                                                  mt == TK_UNSIGNED || mt == TK_FLOAT_KW) ? 4 :
                                                 (mt == TK_SHORT) ? 2 : 1;
                                dummy.size = cx_elem * 2;
                                dummy.is_complex = true;
                            }
                            m->base = zero_cc_type_alloc_base(&dummy);
                        }
                        m->tag = TYPE_PTR;
                        if (ptr_array_type.tag == TYPE_PTR) {
                            m->base = ptr_array_type.base;
                            m->is_const = ptr_array_type.is_const;
                            m->is_volatile = ptr_array_type.is_volatile;
                            m->is_atomic = ptr_array_type.is_atomic;
                        } else if (m->is_func_ptr) {
                            zc_member_finish_fnptr(c, m, member_ptr_start, ptr_depth, star_count, flat_star_start, star_group_depth,
                                                    member_fnp, member_fnp_count, member_fnp_variadic,
                                                    level_fnp, level_fnp_n, level_fnp_var);
                        } else {
                            zc_member_wrap_decl_ptrs(c, m, member_ptr_start, ptr_depth - 1);
                        }
                        if (!is_bitfield && (is_array || is_flexible)) zero_cc_member_make_ptr_array(m, dims, ndims);
                    } else if (!is_bitfield && (is_array || is_flexible)) {
                        ZeroCCType elem_t = zc_member_array_elem_type(
                            m, base_size, base_align, member_is_const,
                            member_is_volatile, member_is_complex);
                        elem_t = zero_cc_member_nest_array_elem(elem_t, dims, ndims);
                        m->tag = TYPE_ARRAY;
                        m->base = zero_cc_type_alloc_base(&elem_t);
                    }
                    zc_member_unwrap_typedef_array(m, is_ptr, is_array || is_flexible);
                    if (m->tag == TYPE_ARRAY || m->tag == TYPE_PTR) m->dec_width = 0;
                    if (m->size > max_size) max_size = m->size;
                }
            } else {
                if (is_bitfield) {
                    size_t m_offset;
                    uint8_t m_bit_off;
                    zc_bitfield_place(&bf_bit_pos, base_size, bit_width,
                                      packed_layout, member_align,
                                      &m_offset, &m_bit_off);
                    in_bitfield = bit_width > 0;
                    current_offset = (bf_bit_pos + 7) / 8;
                    if (mname[0] == '\0' &&
                        (c->tgt.isa == ISA_AARCH32 || c->tgt.isa == ISA_AARCH64) &&
                        (member_align > base_align ? member_align : base_align) > bf_unnamed_align)
                        bf_unnamed_align = member_align > base_align ? member_align : base_align;
                    if (bit_width > 0 && mname[0] != '\0' && struct_member_room(c, &st)) {
                        ZeroCCStructMember *m = &st.members[st.member_count++];
                        snprintf(m->name, sizeof(m->name), "%s", mname);
                        m->offset = m_offset;
                        m->size = base_size;
                        m->align = effective_align;
                        m->is_flexible = false;
                        m->is_bitfield = true;
                        m->bit_offset = m_bit_off;
                        m->bit_width = bit_width;
                        m->is_signed = !is_unsigned;
                        m->is_const = is_ptr ? ((member_ptr_quals & ZC_MEMBER_CONST) != 0) : member_is_const;
                        m->is_volatile = is_ptr ? ((member_ptr_quals & ZC_MEMBER_VOLATILE) != 0) : member_is_volatile;
                        m->is_atomic = is_ptr ? ((member_ptr_quals & ZC_MEMBER_ATOMIC) != 0) : member_is_atomic;
                        m->is_atomic_pointee = is_ptr && member_is_atomic && !((member_ptr_quals & ZC_MEMBER_ATOMIC) != 0);
                        m->is_restrict = is_ptr && ((member_ptr_quals & ZC_MEMBER_RESTRICT) != 0);
                        if (is_typeof) {
                            m->tag = typeof_type.tag;
                            if (typeof_type.base) m->base = zero_cc_type_alloc_base(typeof_type.base);
                        } else {
                            zero_cc_setup_bitfield_type(c, m, mt, type_ident, is_unsigned, member_signed_kw);
                        }
                    }
                } else {
                    /* Regular member */
                    if (in_bitfield) {
                        in_bitfield = false;
                    }
                    current_offset = (current_offset + effective_align - 1) & ~(effective_align - 1);
                    if (mname[0] != '\0' && struct_member_room(c, &st)) {
                        ZeroCCStructMember *m = &st.members[st.member_count++];
                        snprintf(m->name, sizeof(m->name), "%s", mname);
                        m->offset = current_offset;
                        m->size = is_flexible ? 0 : (member_vla ? 0 : (base_size * elem_count));
                        m->align = effective_align;
                        m->is_flexible = is_flexible;
                        m->is_bitfield = false;
                        m->bit_offset = 0;
                        m->bit_width = 0;
                        if (member_vla) {
                            m->is_vla = true;
                            m->vla_dim = member_vla_expr;
                            m->vla_elem_size = base_size * (elem_count / 2);
                        }
                        m->is_signed = !is_unsigned;
                        m->is_const = is_ptr ? ((member_ptr_quals & ZC_MEMBER_CONST) != 0) : member_is_const;
                        m->is_volatile = is_ptr ? ((member_ptr_quals & ZC_MEMBER_VOLATILE) != 0) : member_is_volatile;
                        m->is_atomic = is_ptr ? ((member_ptr_quals & ZC_MEMBER_ATOMIC) != 0) : member_is_atomic;
                        m->is_atomic_pointee = is_ptr && member_is_atomic && !((member_ptr_quals & ZC_MEMBER_ATOMIC) != 0);
                        m->is_restrict = is_ptr && ((member_ptr_quals & ZC_MEMBER_RESTRICT) != 0);
                        m->is_complex = member_cx_scalar;
                        m->is_long_double = member_is_long_double && !is_ptr;
                        m->is_func_ptr = member_is_func_ptr;
                        if (is_typeof) {
                            m->tag = typeof_type.tag;
                            if (typeof_type.base) m->base = zero_cc_type_alloc_base(typeof_type.base);
                        }
                        else if (mt == TK_CHAR && !is_unsigned && !member_signed_kw) {
                            m->tag = zc_plain_char_unsigned(c) ? TYPE_UINT8 : TYPE_INT8;
                            m->is_signed = !zc_plain_char_unsigned(c);
                            m->is_plain_char = true;
                        }
                        else if (mt == TK_BOOL_KW) m->tag = TYPE_BOOL;
                        else if (mt == TK_CHAR) m->tag = is_unsigned ? TYPE_UINT8 : TYPE_INT8;
                        else if (mt == TK_SHORT) m->tag = is_unsigned ? TYPE_UINT16 : TYPE_INT16;
                        else if (mt == TK_FLOAT_KW) m->tag = TYPE_FLOAT;
                        else if (mt == TK_INT) m->tag = is_unsigned ? TYPE_UINT32 : TYPE_INT32;
                        else if (mt == TK_DOUBLE_KW) m->tag = TYPE_DOUBLE;
                        else if (mt == TK_LONG || mt == TK_VOID) {
                        if (mt == TK_VOID) m->tag = TYPE_INT64;
                        else if (member_is_long_double) m->tag = TYPE_DOUBLE;
                        else if (member_is_long_long || !zc_target_is_32bit(c)) {
                            m->tag = is_unsigned ? TYPE_UINT64 : TYPE_INT64;
                        } else {
                            m->tag = is_unsigned ? TYPE_UINT32 : TYPE_INT32;
                        }
                    }
                        else if (mt == TK_IDENT && member_is_float128) { m->tag = TYPE_DOUBLE; m->is_float128 = true; }
                        else if (mt == TK_IDENT && member_is_long_double) m->tag = TYPE_DOUBLE;
                    else if (mt == TK_IDENT && member_decimal) {
                        m->tag = member_decimal == 32 ? TYPE_FLOAT : TYPE_DOUBLE;
                        m->is_decimal = true;
                        m->dec_width = (uint8_t)member_decimal;
                    }
                        else if (mt == TK_IDENT && member_int128_kind) {
                            m->tag = (member_int128_kind == 2 || is_unsigned) ? TYPE_UINT128 : TYPE_INT128;
                        }
                        else if (mt == TK_IDENT) {
                            ZeroCCType *td = zero_cc_find_typedef(c, type_ident);
                            if (!td) td = zero_cc_find_struct(c, type_ident);
                            if (td && td->tag == TYPE_UNION) m->tag = TYPE_UNION;
                            else m->tag = TYPE_STRUCT;
                            if (td && td->is_half && !is_ptr) { m->tag = TYPE_UINT16; m->is_half = true; }
                        if (td && td->is_bf16 && !is_ptr) { m->tag = TYPE_UINT16; m->is_bf16 = true; }
                            /* By-value member: base = the struct itself. Pointer
                             * member (`t *p`): base = the pointee (C5). */
                            if (td) {
                                {
                            ZeroCCType pt = *td;
                            /* Leading qualifier attaches to the base type:
                             * `const T *p` = pointer to const T (c-torture
                             * 20040708-1, 961004-1). */
                            if (is_ptr) {
                                if (member_is_const) pt.is_const = true;
                                if (member_is_volatile) pt.is_volatile = true;
                            } else {
                                m->is_const = member_is_const;
                                m->is_volatile = member_is_volatile;
                            }
                            m->base = zero_cc_type_alloc_base(&pt);
                        }
                            }
                        }
                        else m->tag = TYPE_INT32;
                        if (member_vec_size > 0 && !is_ptr && m->base == NULL &&
                            !is_array && !is_flexible && !is_bitfield) {
                            ZeroCCType elem;
                            memset(&elem, 0, sizeof(elem));
                            elem.tag = m->tag;
                            elem.size = base_size;
                            elem.align = base_align;
                            elem.is_const = member_is_const;
                            elem.is_volatile = member_is_volatile;
                            ZeroCCType vt = zero_cc_type_vector(&elem, member_vec_size);
                            m->tag = vt.tag;
                            m->size = vt.size;
                            m->align = vt.align;
                            m->base = vt.base;
                            if (m->align > st.align) st.align = m->align;
                        }
                        if (is_ptr) {
                            if (!m->base) {
                                ZeroCCType dummy = zc_member_pointee(m, mt, pointee_size, pointee_align,
                                                                     member_is_const, member_is_volatile, member_is_long_double && !zc_long_double_is_double(c));
                                if (member_is_complex &&
                                    (mt == TK_DOUBLE_KW || mt == TK_FLOAT_KW ||
                                     mt == TK_INT || mt == TK_SIGNED ||
                                     mt == TK_UNSIGNED || mt == TK_SHORT ||
                                     mt == TK_CHAR || mt == TK_BOOL_KW ||
                                     mt == TK_LONG)) {
                                    /* pointee = the complex object: element size x2 */
                                    size_t cx_elem = (mt == TK_DOUBLE_KW || mt == TK_LONG) ? 8 :
                                                     (mt == TK_INT || mt == TK_SIGNED ||
                                                      mt == TK_UNSIGNED || mt == TK_FLOAT_KW) ? 4 :
                                                     (mt == TK_SHORT) ? 2 : 1;
                                    dummy.size = cx_elem * 2;
                                    dummy.is_complex = true;
                                }
                                m->base = zero_cc_type_alloc_base(&dummy);
                            }
                            m->tag = TYPE_PTR;
                            if (ptr_array_type.tag == TYPE_PTR) {
                                m->base = ptr_array_type.base;
                                m->is_const = ptr_array_type.is_const;
                                m->is_volatile = ptr_array_type.is_volatile;
                                m->is_atomic = ptr_array_type.is_atomic;
                            } else if (m->is_func_ptr) {
                                zc_member_finish_fnptr(c, m, member_ptr_start, ptr_depth, star_count, flat_star_start, star_group_depth,
                                                        member_fnp, member_fnp_count, member_fnp_variadic,
                                                        level_fnp, level_fnp_n, level_fnp_var);
                            } else {
                                zc_member_wrap_decl_ptrs(c, m, member_ptr_start, ptr_depth - 1);
                            }
                            if (!is_bitfield && (is_array || is_flexible)) zero_cc_member_make_ptr_array(m, dims, ndims);
                        } else if (is_array || is_flexible) {
                            ZeroCCType elem_t = zc_member_array_elem_type(
                                m, base_size, base_align, member_is_const,
                                member_is_volatile, member_is_complex);
                            elem_t = zero_cc_member_nest_array_elem(elem_t, dims, ndims);
                            m->tag = TYPE_ARRAY;
                            m->base = zero_cc_type_alloc_base(&elem_t);
                        }
                        zc_member_unwrap_typedef_array(m, is_ptr, is_array || is_flexible);
                        if (m->tag == TYPE_ARRAY || m->tag == TYPE_PTR) m->dec_width = 0;
                        if (!is_flexible) {
                            current_offset += m->size + (member_vla ? 2 * m->vla_elem_size : 0);
                            bf_bit_pos = current_offset * 8;
                        }
                    }
                }
            }
            while (c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                c->lex.token_pos++;
                size_t c_ptr_start = c->lex.token_pos;
                int c_ptr_depth = 0;
                unsigned c_member_ptr_quals = zc_member_parse_ptr_run(c, &c_ptr_depth);
                bool c_is_ptr = c_ptr_depth > 0;
                int ptr_sz = zc_target_ptr_size(c);
                size_t c_base_align = c_is_ptr ? (size_t)ptr_sz : base_align;
                size_t c_base_size = c_is_ptr ? (size_t)ptr_sz : base_size;
                size_t c_effective_align = member_align > c_base_align ? member_align : c_base_align;
                if (c->default_pack > 0 && c_effective_align > (size_t)c->default_pack) c_effective_align = (size_t)c->default_pack;
                if (c_effective_align > st.align) st.align = c_effective_align;

                char c_mname[128] = "";
                if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                    snprintf(c_mname, sizeof(c_mname), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                    c->lex.token_pos++;
                }

                size_t c_elem_count = 1;
                size_t c_dims[8] = {0};
                int c_ndims = 0;
                bool c_is_flexible = false;
                bool c_is_array = false;
                /* GNU variably-modified member (see the paths above). */
                bool c_member_vla = false;
                size_t c_member_vla_expr = 0;
                int c_member_vla_count = 0;
                /* Multi-dimensional arrays: T a[d1][d2]... (C99 6.7.2.1).
                 * Dimensions are constant expressions (C99 6.7.2.1p3):
                 * `char buf[72*1024*1024];` - evaluated, not just a NUM. */
                while (c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                    c_is_array = true;
                    c->lex.token_pos++;
                    size_t dim = 1;
                    if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) {
                        c_is_flexible = true;
                        dim = 0;
                    } else if (zc_typedef_dim_is_const(c, c->lex.token_pos)) {
                        int64_t cd = zero_cc_eval_const_expr(c);
                        if (cd >= 0) { dim = (size_t)cd; if (cd == 0) c_is_flexible = true; }
                    } else if (is_union) {
                        diag_report_error_at_token(c,
                            "union member with variably-modified type is not supported");
                        c_member_vla_count = 2; /* suppress later handling */
                        c->lex.token_pos++;
                        dim = 1;
                    } else {
                        c_member_vla = true;
                        c_member_vla_count++;
                        if (c_member_vla_count == 1) {
                            ZeroCCASTArena *tua = zc_ensure_tu_ast_arena(c);
                            if (tua) c_member_vla_expr = parse_expr_ast_internal(c, tua);
                        } else
                            diag_report_error_at_token(c,
                                "multiple variable dimensions in a struct member are not supported");
                        dim = 2; /* GCC placeholder for the static layout */
                    }
                    if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                    if (c_is_flexible) break;
                    c_elem_count *= dim;
                    if (c_ndims < 8) c_dims[c_ndims++] = dim;
                }

                bool c_is_bitfield = false;
                uint8_t c_bit_width = 0;
                if (c->lex.tokens[c->lex.token_pos].type == TK_COLON) {
                    c_is_bitfield = true;
                    c->lex.token_pos++;
                    int64_t bw = zero_cc_eval_const_expr(c);
                    c_bit_width = (bw > 0) ? (uint8_t)bw : 0;
                }
                /* GNU aligned(N) trailing the member declarator:
                 * `short s __attribute__((aligned(2), packed));` */
                {
                    size_t probe = 0;
                    while (zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) {
                        if (probe > member_align) member_align = probe;
                    }
                    if (member_vec_size == 0 &&
                        zero_cc_parse_vector_attr(c, &c->lex.token_pos, &probe)) {
                        member_vec_size = probe;
                        if (probe > member_align) member_align = probe;
                    }
                }
                c_effective_align = member_align > c_base_align ? member_align : c_base_align;
                if (c->default_pack > 0 && c_effective_align > (size_t)c->default_pack) c_effective_align = (size_t)c->default_pack;
                if (c_effective_align > st.align) st.align = c_effective_align;

                if (is_union) {
                    if (struct_member_room(c, &st) && c_mname[0] != '\0') {
                        ZeroCCStructMember *m = &st.members[st.member_count++];
                        snprintf(m->name, sizeof(m->name), "%s", c_mname);
                        m->offset = 0;
                        m->size = c_is_bitfield ? c_base_size : (c_base_size * c_elem_count);
                        m->align = c_effective_align;
                        m->is_flexible = false;
                        m->is_bitfield = c_is_bitfield;
                        m->bit_offset = 0;
                        m->bit_width = c_is_bitfield ? c_bit_width : (uint8_t)(c_base_size * 8);
                        m->is_signed = !is_unsigned;
                        m->is_const = c_is_ptr ? ((c_member_ptr_quals & ZC_MEMBER_CONST) != 0) : member_is_const;
                        m->is_volatile = c_is_ptr ? ((c_member_ptr_quals & ZC_MEMBER_VOLATILE) != 0) : member_is_volatile;
                        m->is_atomic = c_is_ptr ? ((c_member_ptr_quals & ZC_MEMBER_ATOMIC) != 0) : member_is_atomic;
                        m->is_atomic_pointee = c_is_ptr && member_is_atomic && !((c_member_ptr_quals & ZC_MEMBER_ATOMIC) != 0);
                        m->is_restrict = c_is_ptr && ((c_member_ptr_quals & ZC_MEMBER_RESTRICT) != 0);
                        m->is_complex = member_cx_scalar;
                        m->is_long_double = member_is_long_double && !is_ptr;
                        m->is_func_ptr = member_is_func_ptr;
                        if (is_typeof) {
                            m->tag = typeof_type.tag;
                            if (typeof_type.base) m->base = zero_cc_type_alloc_base(typeof_type.base);
                        }
                        else if (mt == TK_CHAR && !is_unsigned && !member_signed_kw) {
                            m->tag = zc_plain_char_unsigned(c) ? TYPE_UINT8 : TYPE_INT8;
                            m->is_signed = !zc_plain_char_unsigned(c);
                            m->is_plain_char = true;
                        }
                        else if (mt == TK_BOOL_KW) m->tag = TYPE_BOOL;
                        else if (mt == TK_CHAR) m->tag = is_unsigned ? TYPE_UINT8 : TYPE_INT8;
                        else if (mt == TK_SHORT) m->tag = is_unsigned ? TYPE_UINT16 : TYPE_INT16;
                        else if (mt == TK_FLOAT_KW) m->tag = TYPE_FLOAT;
                        else if (mt == TK_INT) m->tag = is_unsigned ? TYPE_UINT32 : TYPE_INT32;
                        else if (mt == TK_DOUBLE_KW) m->tag = TYPE_DOUBLE;
                        else if (mt == TK_LONG || mt == TK_VOID) {
                        if (mt == TK_VOID) m->tag = TYPE_INT64;
                        else if (member_is_long_double) m->tag = TYPE_DOUBLE;
                        else if (member_is_long_long || !zc_target_is_32bit(c)) {
                            m->tag = is_unsigned ? TYPE_UINT64 : TYPE_INT64;
                        } else {
                            m->tag = is_unsigned ? TYPE_UINT32 : TYPE_INT32;
                        }
                    }
                        else if (mt == TK_IDENT && member_is_float128) { m->tag = TYPE_DOUBLE; m->is_float128 = true; }
                        else if (mt == TK_IDENT && member_is_long_double) m->tag = TYPE_DOUBLE;
                    else if (mt == TK_IDENT && member_decimal) {
                        m->tag = member_decimal == 32 ? TYPE_FLOAT : TYPE_DOUBLE;
                        m->is_decimal = true;
                        m->dec_width = (uint8_t)member_decimal;
                    }
                        else if (mt == TK_IDENT) {
                            ZeroCCType *td = zero_cc_find_typedef(c, type_ident);
                            if (!td) td = zero_cc_find_struct(c, type_ident);
                            if (td && td->tag == TYPE_UNION) m->tag = TYPE_UNION;
                            else m->tag = TYPE_STRUCT;
                            if (td && td->is_half && !is_ptr) { m->tag = TYPE_UINT16; m->is_half = true; }
                        if (td && td->is_bf16 && !is_ptr) { m->tag = TYPE_UINT16; m->is_bf16 = true; }
                            if (td) {
                                {
                            ZeroCCType pt = *td;
                            /* Leading qualifier attaches to the base type:
                             * `const T *p` = pointer to const T (c-torture
                             * 20040708-1, 961004-1).  Keyed off c_is_ptr:
                             * in a comma list the CURRENT declarator's
                             * pointer-ness decides (not the first one's). */
                            if (c_is_ptr) {
                                if (member_is_const) pt.is_const = true;
                                if (member_is_volatile) pt.is_volatile = true;
                            } else {
                                m->is_const = member_is_const;
                                m->is_volatile = member_is_volatile;
                            }
                            m->base = zero_cc_type_alloc_base(&pt);
                        }
                            }
                        }
                        else m->tag = TYPE_INT32;
                        if (c_is_ptr) {
                            /* Only synthesize a dummy pointee when the type
                             * wasn't a named struct/typedef (m->base already
                             * holds the real pointee then - clobbering it
                             * with an anonymous struct broke `A *e, *f;`
                             * comma lists, c-torture pr113623). */
                            if (!m->base) {
                                ZeroCCType dummy = zc_member_pointee(m, mt, pointee_size, pointee_align,
                                                                     member_is_const, member_is_volatile, member_is_long_double && !zc_long_double_is_double(c));
                                m->base = zero_cc_type_alloc_base(&dummy);
                            }
                            m->tag = TYPE_PTR;
                            if (m->is_func_ptr) {
                                /* Function-pointer member: the member's base
                                 * is the function's RETURN type, and the
                                 * declarator's star run belongs to that
                                 * return (`int *(*f)(long)` returns `int *`;
                                 * c-torture 20010102-1).  Wrap the base with
                                 * all c_ptr_depth stars - the member's own
                                 * PTR tag is the funcptr layer itself. */
                                zc_member_wrap_decl_ptrs(c, m, c_ptr_start, c_ptr_depth);
                                zero_cc_member_attach_fn_params(m, member_fnp, member_fnp_count,
                                                                member_fnp_variadic);
                            } else {
                                zc_member_wrap_decl_ptrs(c, m, c_ptr_start, c_ptr_depth - 1);
                            }
                            if (!c_is_bitfield && (c_is_array || c_is_flexible)) zero_cc_member_make_ptr_array(m, c_dims, c_ndims);
                        } else if (!c_is_bitfield && (c_is_array || c_is_flexible)) {
                            ZeroCCType elem_t = zc_member_array_elem_type(
                                m, base_size, base_align, member_is_const,
                                member_is_volatile, member_is_complex);
                            elem_t = zero_cc_member_nest_array_elem(elem_t, c_dims, c_ndims);
                            m->tag = TYPE_ARRAY;
                            m->base = zero_cc_type_alloc_base(&elem_t);
                        }
                        zc_member_unwrap_typedef_array(m, c_is_ptr, c_is_array || c_is_flexible);
                        if (m->tag == TYPE_ARRAY || m->tag == TYPE_PTR) m->dec_width = 0;
                        if (member_vec_size > 0 && !c_is_ptr && m->base == NULL &&
                            !c_is_array && !c_is_flexible && !c_is_bitfield) {
                            ZeroCCType elem;
                            memset(&elem, 0, sizeof(elem));
                            elem.tag = m->tag;
                            elem.size = base_size;
                            elem.align = base_align;
                            elem.is_const = member_is_const;
                            elem.is_volatile = member_is_volatile;
                            ZeroCCType vt = zero_cc_type_vector(&elem, member_vec_size);
                            m->tag = vt.tag;
                            m->size = vt.size;
                            m->align = vt.align;
                            m->base = vt.base;
                        }
                        if (m->size > max_size) max_size = m->size;
                    }
                } else if (c_is_bitfield) {
                    size_t m_offset;
                    uint8_t m_bit_off;
                    zc_bitfield_place(&bf_bit_pos, c_base_size, c_bit_width,
                                      packed_layout, member_align,
                                      &m_offset, &m_bit_off);
                    in_bitfield = c_bit_width > 0;
                    current_offset = (bf_bit_pos + 7) / 8;
                    if (c_mname[0] == '\0' &&
                        (c->tgt.isa == ISA_AARCH32 || c->tgt.isa == ISA_AARCH64) &&
                        (member_align > c_base_align ? member_align : c_base_align) > bf_unnamed_align)
                        bf_unnamed_align = member_align > c_base_align ? member_align : c_base_align;
                    if (c_bit_width > 0 && c_mname[0] != '\0' && struct_member_room(c, &st)) {
                        ZeroCCStructMember *m = &st.members[st.member_count++];
                        snprintf(m->name, sizeof(m->name), "%s", c_mname);
                        m->offset = m_offset;
                        m->size = c_base_size;
                        m->align = c_effective_align;
                        m->is_flexible = false;
                        m->is_bitfield = true;
                        m->bit_offset = m_bit_off;
                        m->bit_width = c_bit_width;
                        m->is_const = c_is_ptr ? ((c_member_ptr_quals & ZC_MEMBER_CONST) != 0) : member_is_const;
                        m->is_volatile = c_is_ptr ? ((c_member_ptr_quals & ZC_MEMBER_VOLATILE) != 0) : member_is_volatile;
                        m->is_atomic = c_is_ptr ? ((c_member_ptr_quals & ZC_MEMBER_ATOMIC) != 0) : member_is_atomic;
                        m->is_atomic_pointee = c_is_ptr && member_is_atomic && !((c_member_ptr_quals & ZC_MEMBER_ATOMIC) != 0);
                        m->is_restrict = c_is_ptr && ((c_member_ptr_quals & ZC_MEMBER_RESTRICT) != 0);
                        zero_cc_setup_bitfield_type(c, m, mt, type_ident, is_unsigned, member_signed_kw);
                    }
                } else {
                    if (in_bitfield) {
                        in_bitfield = false;
                    }
                    current_offset = (current_offset + c_effective_align - 1) & ~(c_effective_align - 1);
                    if (c_mname[0] != '\0' && struct_member_room(c, &st)) {
                        ZeroCCStructMember *m = &st.members[st.member_count++];
                        snprintf(m->name, sizeof(m->name), "%s", c_mname);
                        m->offset = current_offset;
                        m->size = c_is_flexible ? 0 : (c_member_vla ? 0 : (c_base_size * c_elem_count));
                        m->align = c_effective_align;
                        m->is_flexible = c_is_flexible;
                        m->is_bitfield = false;
                        m->bit_offset = 0;
                        m->bit_width = 0;
                        if (c_member_vla) {
                            m->is_vla = true;
                            m->vla_dim = c_member_vla_expr;
                            m->vla_elem_size = c_base_size * (c_elem_count / 2);
                        }
                        m->is_signed = !is_unsigned;
                        m->is_const = c_is_ptr ? ((c_member_ptr_quals & ZC_MEMBER_CONST) != 0) : member_is_const;
                        m->is_volatile = c_is_ptr ? ((c_member_ptr_quals & ZC_MEMBER_VOLATILE) != 0) : member_is_volatile;
                        m->is_atomic = c_is_ptr ? ((c_member_ptr_quals & ZC_MEMBER_ATOMIC) != 0) : member_is_atomic;
                        m->is_atomic_pointee = c_is_ptr && member_is_atomic && !((c_member_ptr_quals & ZC_MEMBER_ATOMIC) != 0);
                        m->is_restrict = c_is_ptr && ((c_member_ptr_quals & ZC_MEMBER_RESTRICT) != 0);
                        m->is_complex = member_cx_scalar;
                        m->is_long_double = member_is_long_double && !is_ptr;
                        m->is_func_ptr = member_is_func_ptr;
                        if (is_typeof) {
                            m->tag = typeof_type.tag;
                            if (typeof_type.base) m->base = zero_cc_type_alloc_base(typeof_type.base);
                        }
                        else if (mt == TK_CHAR && !is_unsigned && !member_signed_kw) {
                            m->tag = zc_plain_char_unsigned(c) ? TYPE_UINT8 : TYPE_INT8;
                            m->is_signed = !zc_plain_char_unsigned(c);
                            m->is_plain_char = true;
                        }
                        else if (mt == TK_BOOL_KW) m->tag = TYPE_BOOL;
                        else if (mt == TK_CHAR) m->tag = is_unsigned ? TYPE_UINT8 : TYPE_INT8;
                        else if (mt == TK_SHORT) m->tag = is_unsigned ? TYPE_UINT16 : TYPE_INT16;
                        else if (mt == TK_FLOAT_KW) m->tag = TYPE_FLOAT;
                        else if (mt == TK_INT) m->tag = is_unsigned ? TYPE_UINT32 : TYPE_INT32;
                        else if (mt == TK_DOUBLE_KW) m->tag = TYPE_DOUBLE;
                        else if (mt == TK_LONG || mt == TK_VOID) {
                        if (mt == TK_VOID) m->tag = TYPE_INT64;
                        else if (member_is_long_double) m->tag = TYPE_DOUBLE;
                        else if (member_is_long_long || !zc_target_is_32bit(c)) {
                            m->tag = is_unsigned ? TYPE_UINT64 : TYPE_INT64;
                        } else {
                            m->tag = is_unsigned ? TYPE_UINT32 : TYPE_INT32;
                        }
                    }
                        else if (mt == TK_IDENT && member_is_float128) { m->tag = TYPE_DOUBLE; m->is_float128 = true; }
                        else if (mt == TK_IDENT && member_is_long_double) m->tag = TYPE_DOUBLE;
                    else if (mt == TK_IDENT && member_decimal) {
                        m->tag = member_decimal == 32 ? TYPE_FLOAT : TYPE_DOUBLE;
                        m->is_decimal = true;
                        m->dec_width = (uint8_t)member_decimal;
                    }
                        else if (mt == TK_IDENT) {
                            ZeroCCType *td = zero_cc_find_typedef(c, type_ident);
                            if (!td) td = zero_cc_find_struct(c, type_ident);
                            if (td && td->tag == TYPE_UNION) m->tag = TYPE_UNION;
                            else m->tag = TYPE_STRUCT;
                            if (td && td->is_half && !is_ptr) { m->tag = TYPE_UINT16; m->is_half = true; }
                        if (td && td->is_bf16 && !is_ptr) { m->tag = TYPE_UINT16; m->is_bf16 = true; }
                            if (td) {
                                {
                            ZeroCCType pt = *td;
                            /* Leading qualifier attaches to the base type:
                             * `const T *p` = pointer to const T (c-torture
                             * 20040708-1, 961004-1).  Keyed off c_is_ptr:
                             * in a comma list the CURRENT declarator's
                             * pointer-ness decides (not the first one's). */
                            if (c_is_ptr) {
                                if (member_is_const) pt.is_const = true;
                                if (member_is_volatile) pt.is_volatile = true;
                            } else {
                                m->is_const = member_is_const;
                                m->is_volatile = member_is_volatile;
                            }
                            m->base = zero_cc_type_alloc_base(&pt);
                        }
                            }
                        }
                        else m->tag = TYPE_INT32;
                        if (c_is_ptr) {
                            /* Only synthesize a dummy pointee when the type
                             * wasn't a named struct/typedef (m->base already
                             * holds the real pointee then - clobbering it
                             * with an anonymous struct broke `A *e, *f;`
                             * comma lists, c-torture pr113623). */
                            if (!m->base) {
                                ZeroCCType dummy = zc_member_pointee(m, mt, pointee_size, pointee_align,
                                                                     member_is_const, member_is_volatile, member_is_long_double && !zc_long_double_is_double(c));
                                m->base = zero_cc_type_alloc_base(&dummy);
                            }
                            m->tag = TYPE_PTR;
                            if (m->is_func_ptr) {
                                /* Function-pointer member: base = the
                                 * function's RETURN type (see the union
                                 * branch above). */
                                zc_member_wrap_decl_ptrs(c, m, c_ptr_start, c_ptr_depth);
                                zero_cc_member_attach_fn_params(m, member_fnp, member_fnp_count,
                                                                member_fnp_variadic);
                            } else {
                                zc_member_wrap_decl_ptrs(c, m, c_ptr_start, c_ptr_depth - 1);
                            }
                            if (!c_is_bitfield && (c_is_array || c_is_flexible)) zero_cc_member_make_ptr_array(m, c_dims, c_ndims);
                        } else if (c_is_array || c_is_flexible) {
                            ZeroCCType elem_t = zc_member_array_elem_type(
                                m, base_size, base_align, member_is_const,
                                member_is_volatile, member_is_complex);
                            elem_t = zero_cc_member_nest_array_elem(elem_t, c_dims, c_ndims);
                            m->tag = TYPE_ARRAY;
                            m->base = zero_cc_type_alloc_base(&elem_t);
                        }
                        zc_member_unwrap_typedef_array(m, c_is_ptr, c_is_array || c_is_flexible);
                        if (m->tag == TYPE_ARRAY || m->tag == TYPE_PTR) m->dec_width = 0;
                        if (member_vec_size > 0 && !c_is_ptr && m->base == NULL &&
                            !c_is_array && !c_is_flexible && !c_is_bitfield) {
                            ZeroCCType elem;
                            memset(&elem, 0, sizeof(elem));
                            elem.tag = m->tag;
                            elem.size = base_size;
                            elem.align = base_align;
                            elem.is_const = member_is_const;
                            elem.is_volatile = member_is_volatile;
                            ZeroCCType vt = zero_cc_type_vector(&elem, member_vec_size);
                            m->tag = vt.tag;
                            m->size = vt.size;
                            m->align = vt.align;
                            m->base = vt.base;
                        }
                        if (!c_is_flexible) {
                            current_offset += m->size + (c_member_vla ? 2 * m->vla_elem_size : 0);
                            bf_bit_pos = current_offset * 8;
                        }
                    }
                }
            }
        }
        if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
        if (c->lex.token_pos == iter_start) {
            diag_report_error_at_token(c, "unexpected token in struct/union definition");
            c->lex.token_pos++;
        }
    }
    if (in_bitfield) {
        in_bitfield = false;
    }
    /* Sprint 450: struct alignment is the max of the stored members'
     * alignments, anonymous-member alignment, and (ARM only) unnamed
     * bit-field alignment.  Recomputing here, rather than trusting the
     * running st.align, keeps an unnamed/zero-width bit-field from
     * raising the alignment on x86-64/RISC-V, where GCC ignores it. */
    {
        size_t final_align = anon_align_max;
        if (bf_unnamed_align > final_align) final_align = bf_unnamed_align;
        for (size_t mi = 0; mi < st.member_count; mi++)
            if (st.members[mi].align > final_align)
                final_align = st.members[mi].align;
        st.align = final_align;
    }
    if (is_union) {
        st.size = (max_size + st.align - 1) & ~(st.align - 1);
    } else {
        st.size = (current_offset + st.align - 1) & ~(st.align - 1);
    }
    /* GNU variably-modified struct: mark it so the TypeInfo conversion,
     * sizeof, allocation, and the by-value (ptr, size) parameter ABI can
     * find the VLA members. */
    if (!is_union) {
        st.is_vla_struct = false;
        for (size_t mi = 0; mi < st.member_count; mi++) {
            if (st.members[mi].is_vla) { st.is_vla_struct = true; break; }
        }
    }
    /* Apply #pragma pack to final struct alignment */
    if (c->default_pack > 0 && st.align > (size_t)c->default_pack) {
        st.align = (size_t)c->default_pack;
        st.size = is_union ? ((max_size + st.align - 1) & ~(st.align - 1))
                           : ((current_offset + st.align - 1) & ~(st.align - 1));
    }
    if (st.align == 0) st.align = 1;
    if (c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) c->lex.token_pos++;
    bool trailing_packed = zero_cc_consume_packed_attr(c);
    if (trailing_packed && !is_packed && !packed_layout && !is_union) {
        /* Packed only became known after the body: redo the layout
         * with packed rules. */
        size_t end_bits = zc_relayout_packed(&st);
        current_offset = (end_bits + 7) / 8;
    }
    is_packed |= trailing_packed;
    if (is_packed) {
        /* AAPCS/AAPCS64 still count unnamed bit-field alignment in a
         * packed struct; everywhere else the alignment is 1. */
        st.align = bf_unnamed_align;
        size_t raw = is_union ? max_size : current_offset;
        st.size = (raw + st.align - 1) & ~(st.align - 1);
    }
    c->default_pack = orig_pack;
    return st;
}


