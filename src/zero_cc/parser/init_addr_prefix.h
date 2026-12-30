/* Brace-initializer address prefixes: cast/grouping ops around an
 * address leaf and trailing +/- scaling (Sprints 831/839/840).
 * Shared by the static brace and scalar initializer paths. */
#ifndef ZERO_CC_PARSER_INIT_ADDR_PREFIX_H
#define ZERO_CC_PARSER_INIT_ADDR_PREFIX_H

#include "zero_cc/parser/parser.h"
#include "zero_cc/parser/const_eval.h"
#include "zero_cc/parser/init_common.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/types/emit_helpers.h"

/* A symbolic string atom keeps its token and byte addend. Only the
 * relocation producer materializes its bytes. */
typedef struct {
    const ZeroCCToken *literal;
    size_t end;
    size_t unit;
    int64_t addend;
} ZcInitStringAddr;

/* Call at a checked string token. Some callers handle only literal decay;
 * address-of callers also price a subscript. Keep the input cursor intact. */
static inline ZcInitStringAddr zc_init_string_addr(ZeroCCCompiler *c, size_t pos,
                                                   bool subscript) {
    const ZeroCCToken *literal = &c->lex.tokens[pos];
    ZcInitStringAddr addr = { literal, pos + 1, zc_token_string_width(literal), 0 };
    if (subscript && addr.end < c->lex.token_count && c->lex.tokens[addr.end].type == TK_LBRACKET) {
        size_t save = c->lex.token_pos;
        c->lex.token_pos = addr.end + 1;
        int64_t index = zero_cc_eval_const_expr(c);
        addr.end = c->lex.token_pos;
        c->lex.token_pos = save;
        if (addr.end < c->lex.token_count && c->lex.tokens[addr.end].type == TK_RBRACKET) addr.end++;
        addr.addend = index * (int64_t)addr.unit;
    }
    return addr;
}

typedef enum {
    ZC_INIT_STRING_SPLIT,
    ZC_INIT_STRING_FOLD,
    ZC_INIT_STRING_KEEP_LITERAL,
} ZcInitStringLayout;

/* Record one token-backed string address, including the legacy layout
 * choices of its destination. KEEP_LITERAL preserves the literal bytes
 * even when an older adapter would have run out of relocation slots. */
static inline void zc_record_init_string_addr(ZeroCCCompiler *c, const ZcInitStringAddr *addr,
                                              size_t patch, ZcInitStringLayout layout) {
    bool has_slot = c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS;
    if (!has_slot && layout != ZC_INIT_STRING_KEEP_LITERAL) return;
    size_t rodata = zc_emit_token_string(&c->out.rodata_section, addr->literal);
    if (!has_slot) return;
    size_t addend = (size_t)addr->addend;
    if (layout == ZC_INIT_STRING_FOLD) {
        rodata += addend;
        addend = 0;
    }
    ZeroCCDataReloc dr = {.data_patch_offset = patch, .target_kind = 0,
        .rodata_offset = rodata, .target_data_offset = addend, .target_global_idx = -1};
    zc_record_static_init_reloc(c, &dr);
}

/* Sprint 831: casts/grouping parens may wrap the address in any order
 * (`(char **)(&data)`, `(&data)`; PCRE2 pcre2posix_test tables).
 * Sprint 840: record the prefix ops outer-to-inner.  A trailing +/-
 * constant scales by the type of its left operand, which depends on
 * where the subtraction sits relative to the grouping closes:
 * `(char *)((&arr[2]) - 1)` subtracts in int units (the cast applies
 * after), `(char *)(int *)(&arr[2]) - 1` in char units (outermost
 * cast), `((char *)(&arr[2])) - 1` in char units (cast inside the
 * closed grouping).  The last cast seen is not the answer. */
typedef struct {
    int n;
    bool is_cast[24];
    size_t scale[24];
    int gdepth;
    bool has_non_pointer_cast;
} ZcAddrPrefix;

static inline size_t zc_skip_addr_prefix(ZeroCCCompiler *c, size_t pos, ZcAddrPrefix *pfx) {
    if (pfx) memset(pfx, 0, sizeof(*pfx));
    while (pos < c->lex.token_count && c->lex.tokens[pos].type == TK_LPAREN) {
        if (!zero_cc_tok_is_type_start(c, pos + 1)) {
            if (pfx) {
                pfx->gdepth++;
                if (pfx->n < 24) { pfx->is_cast[pfx->n] = false; pfx->scale[pfx->n] = 0; pfx->n++; }
            }
            pos++; /* grouping '(' */
            continue;
        }
        size_t tp = pos + 1;
        ZeroCCType cast_t = zero_cc_parse_type_name_at_pos(c, &tp);
        while (tp < c->lex.token_count && c->lex.tokens[tp].type == TK_STAR) {
            tp++;
            cast_t = zero_cc_type_ptr(&cast_t);
        }
        if (tp >= c->lex.token_count || c->lex.tokens[tp].type != TK_RPAREN) break;
        if (pfx && cast_t.tag != TYPE_PTR) pfx->has_non_pointer_cast = true;
        if (pfx && pfx->n < 24) {
            pfx->is_cast[pfx->n] = true;
            pfx->scale[pfx->n] = (cast_t.tag == TYPE_PTR && cast_t.base && cast_t.base->size > 0)
                ? cast_t.base->size : 1;
            pfx->n++;
        }
        pos = tp + 1;
    }
    return pos;
}

/* `&((T *)0)->member` is a null-base integer offset, not an
 * address of a named object. Let the scalar constant evaluator handle
 * the complete expression (including casts and subtraction). The probe
 * is syntactic; parsing a type here could register an anonymous record
 * before the actual constant parser sees it. */
static inline bool zc_probe_null_member_offset(ZeroCCCompiler *c, size_t pos) {
    const ZeroCCToken *t = c->lex.tokens;
    size_t n = c->lex.token_count;
    pos = zc_skip_addr_prefix(c, pos, NULL);
    if (pos + 2 >= n || t[pos++].type != TK_AMP) return false;
    if (t[pos++].type != TK_LPAREN || t[pos++].type != TK_LPAREN ||
        !zero_cc_tok_is_type_start(c, pos)) return false;
    int depth = 1;
    while (pos < n) {
        if (t[pos].type == TK_LPAREN) depth++;
        if (t[pos].type == TK_RPAREN && --depth == 0) break;
        pos++;
    }
    return pos + 4 < n && t[pos - 1].type == TK_STAR &&
           t[pos + 1].type == TK_NUM && t[pos + 1].num_val == 0 &&
           !(t[pos + 1].int_suffix & 8) &&
           t[pos + 2].type == TK_RPAREN && t[pos + 3].type == TK_ARROW &&
           t[pos + 4].type == TK_IDENT;
}

/* Close grouping/address parens at *pos (Sprint 831). */
static inline void zc_close_addr_parens(ZeroCCCompiler *c, size_t *pos, int *pdepth, int *gdepth) {
    while (((pdepth && *pdepth > 0) || *gdepth > 0) && *pos < c->lex.token_count &&
           c->lex.tokens[*pos].type == TK_RPAREN) {
        if (pdepth && *pdepth > 0) (*pdepth)--; else (*gdepth)--;
        (*pos)++;
    }
}

typedef struct {
    const char *first, *second;
    size_t end;
    int function_index;
    int groups;
} ZcInitLabelAddr;

/* A label belongs to the active function, even though its initializer
 * is stored in data. Brace destinations can also take a label difference. */
static inline bool zc_init_label_addr(ZeroCCCompiler *c, size_t pos, int groups,
                                       bool allow_difference, ZcInitLabelAddr *addr) {
    const ZeroCCToken *tokens = c->lex.tokens;
    size_t n = c->lex.token_count;
    if (pos + 1 >= n || tokens[pos].type != TK_LOGAND || tokens[pos + 1].type != TK_IDENT)
        return false;
    const char *first = zc_label_name(c, tokens[pos + 1].str_val);
    const char *second = NULL;
    pos += 2;
    zc_close_addr_parens(c, &pos, NULL, &groups);
    if (allow_difference && pos + 2 < n && tokens[pos].type == TK_MINUS &&
        tokens[pos + 1].type == TK_LOGAND && tokens[pos + 2].type == TK_IDENT) {
        second = zc_label_name(c, tokens[pos + 2].str_val);
        pos += 3;
        zc_close_addr_parens(c, &pos, NULL, &groups);
    }
    /* The body being parsed, not the last function registered: a nested
     * function declared earlier is that. */
    int fn = c->syms.tramp_pool_parse_owner ? (int)(c->syms.tramp_pool_parse_owner - 1) : 0;
    if ((size_t)fn < c->syms.function_count) c->syms.functions[fn].has_static_label_addr = true;
    *addr = (ZcInitLabelAddr){first, second, pos, fn, groups};
    return true;
}

static inline ZeroCCDataReloc zc_init_label_reloc(const ZcInitLabelAddr *addr, size_t patch,
                                                  size_t result_size) {
    ZeroCCDataReloc dr = {.data_patch_offset = patch, .target_global_idx = addr->function_index};
    if (addr->second) {
        dr.target_kind = 6;
        dr.rodata_offset = result_size ? result_size : 4;
        snprintf(dr.target_extern_name, sizeof(dr.target_extern_name),
                 "%.60s - %.60s", addr->first, addr->second);
    } else {
        dr.target_kind = 5;
        snprintf(dr.target_extern_name, sizeof(dr.target_extern_name), "%s", addr->first);
    }
    return dr;
}

/* `static int d = &&b - &&a;`: the constant folder would read it as zero.
 * Takes the whole initializer at `patch`, or nothing. */
static inline bool zc_static_label_difference(ZeroCCCompiler *c, size_t patch, size_t width) {
    ZcAddrPrefix prefix;
    size_t atom = zc_skip_addr_prefix(c, c->lex.token_pos, &prefix);
    ZcInitLabelAddr label;
    if (!zc_init_label_addr(c, atom, prefix.gdepth, true, &label) || !label.second) return false;
    c->lex.token_pos = label.end;
    ZeroCCTokType next = label.end < c->lex.token_count ? c->lex.tokens[label.end].type : TK_EOF;
    if (label.groups || (next != TK_SEMI && next != TK_COMMA)) {
        diag_report_error_at_token(c, "arithmetic on a label difference in a static initializer is not supported");
        return true;
    }
    if (c->out.data_section.length < patch + width) {
        size_t grow = patch + width - c->out.data_section.length;
        zero_cc_buf_ensure(&c->out.data_section, grow);
        c->out.data_section.length = patch + width;
    }
    memset((uint8_t *)c->out.data_section.data + patch, 0, width);
    ZeroCCDataReloc dr = zc_init_label_reloc(&label, patch, width);
    zc_record_static_init_reloc(c, &dr);
    return true;
}

/* Trailing +/- constant on an address leaf, scaled (Sprint 831). */
static inline void zc_addr_const_offset(ZeroCCCompiler *c, size_t *ap, size_t scale, size_t *addoff) {
    if (*ap + 1 < c->lex.token_count && c->lex.tokens[*ap + 1].type == TK_NUM &&
        (c->lex.tokens[*ap].type == TK_PLUS || c->lex.tokens[*ap].type == TK_MINUS)) {
        size_t delta = (size_t)c->lex.tokens[*ap + 1].num_val * (scale ? scale : 1);
        *addoff += c->lex.tokens[*ap].type == TK_MINUS ? -delta : delta;
        *ap += 2;
    }
}

/* Scale for a +/- at this point: type of the left operand.  An op is
 * completed when its grouping has closed (casts complete with their
 * operand).  The subtraction sits inside every uncompleted grouping,
 * so its left operand is the expression inside the deepest such
 * grouping: casts outside it have not applied yet
 * (`(int *)(char *)((&arr[2]) - 1)` subtracts in int units).  With
 * no uncompleted grouping the root is the outermost op; a grouping
 * root takes the type of the expression inside it. */
static inline size_t zc_addr_left_scale(const ZcAddrPrefix *pfx, int pdepth,
                                 int closes, size_t leaf_scale) {
    int n = pfx ? pfx->n : 0;
    int total = n + pdepth;
    if (total == 0) return leaf_scale;
    bool done[40];
    int left = closes;
    bool operand_done = true; /* the address leaf */
    for (int i = total - 1; i >= 0; i--) {
        bool is_cast = i < n && pfx->is_cast[i];
        if (is_cast) {
            done[i] = operand_done;
        } else if (left > 0) {
            left--;
            done[i] = true;
        } else {
            done[i] = false;
        }
        operand_done = done[i];
    }
    int root = 0;
    for (int i = 0; i < total; i++) {
        bool is_cast = i < n && pfx->is_cast[i];
        if (!is_cast && !done[i]) root = i + 1;
    }
    for (int i = root; i < total; i++) {
        if (i < n && pfx->is_cast[i]) return pfx->scale[i] ? pfx->scale[i] : 1;
        if (i >= n) return leaf_scale; /* grouping around the leaf */
        /* grouping root: fall through to the expression inside */
    }
    return leaf_scale;
}

typedef enum {
    ZC_INIT_BAD_OFFSET_NONE,
    ZC_INIT_BAD_OFFSET_ZERO_DIVISOR,
    ZC_INIT_BAD_OFFSET_RUNTIME_SIZE,
    ZC_INIT_BAD_OFFSET_RUNTIME_NAME,
    ZC_INIT_BAD_OFFSET_OVERFLOW,
    ZC_INIT_BAD_OFFSET_INTEGER_MINUS_POINTER,
} ZcInitBadOffsetKind;

typedef struct {
    ZcInitBadOffsetKind kind;
    size_t token;
} ZcInitBadOffset;

static inline const char *zc_init_bad_offset_message(ZcInitBadOffsetKind kind) {
    switch (kind) {
        case ZC_INIT_BAD_OFFSET_RUNTIME_SIZE:
            return "initializer element is not constant: runtime sizeof";
        case ZC_INIT_BAD_OFFSET_RUNTIME_NAME:
            return "initializer element is not constant: local value in division offset";
        case ZC_INIT_BAD_OFFSET_OVERFLOW:
            return "initializer element is not constant: integer arithmetic overflow";
        case ZC_INIT_BAD_OFFSET_INTEGER_MINUS_POINTER:
            return "invalid operands to binary -: cannot subtract a pointer from an integer";
        default:
            return "initializer element is not constant: division by zero";
    }
}

/* Existing address forms may close an operand group before +/- N and
 * an enclosing expression group after it, and offsets may repeat
 * (`((&arr[2]) - 1) + 2`).  Leave untracked delimiters to the brace
 * walker, and diagnose an opener that never closed. */
static inline bool zc_init_grouped_delta(ZeroCCCompiler *c, size_t *pos, size_t *offset,
                                        size_t stride, bool named_atoms, ZcInitBadOffset *bad);

static inline bool zc_walk_init_addr(ZeroCCCompiler *c, size_t *end, int pdepth,
                                    int gdepth, int pdepth0, const ZcAddrPrefix *pfx,
                                    size_t leaf_scale, size_t *addoff, ZcInitBadOffset *bad) {
    size_t ap = *end;
    /* Closes already consumed interleaved with member/index steps. */
    int closes = (pdepth0 - pdepth) + ((pfx ? pfx->gdepth : 0) - gdepth);
    for (;;) {
        int pd = pdepth, gd = gdepth;
        zc_close_addr_parens(c, &ap, &pd, &gd);
        closes += (pdepth - pd) + (gdepth - gd);
        pdepth = pd; gdepth = gd;
        size_t before = ap;
        size_t scale = zc_addr_left_scale(pfx, pdepth0, closes, leaf_scale);
        if (bad) (void)zc_init_grouped_delta(c, &ap, addoff, scale, true, bad);
        else zc_addr_const_offset(c, &ap, scale, addoff);
        if (ap == before) break;
    }
    *end = ap;
    return !pdepth && !gdepth;
}

static inline bool zc_walk_brace_addr(ZeroCCCompiler *c, size_t *end, int pdepth,
                                     int gdepth, int pdepth0, const ZcAddrPrefix *pfx,
                                     size_t leaf_scale, size_t *addoff) {
    return zc_walk_init_addr(c, end, pdepth, gdepth, pdepth0, pfx, leaf_scale, addoff, NULL);
}

static inline void zc_finish_brace_addr(ZeroCCCompiler *c, size_t ap, int pdepth,
                                        int gdepth, int pdepth0, const ZcAddrPrefix *pfx,
                                        size_t leaf_scale, size_t *addoff) {
    bool closed = zc_walk_brace_addr(c, &ap, pdepth, gdepth, pdepth0, pfx, leaf_scale, addoff);
    c->lex.token_pos = ap;
    if (!closed) diag_report_error_at_token(c, "unclosed parentheses in brace address initializer");
}

static inline ZeroCCSym *zc_find_static_local(ZeroCCCompiler *c, const char *name) {
    for (size_t li = c->loc.count; li > 0; li--) {
        ZeroCCSym *ls = &c->loc.syms[li - 1];
        if (strcmp(ls->name, name) == 0 && ls->is_static_local) return ls;
    }
    return NULL;
}

/* A pointer leaf denotes the visible block static, even if a file
 * object has the same name. Non-pointer compatibility leaves keep
 * their existing global-first lookup. */
static inline ZeroCCGlobalVar *zc_init_brace_storage(ZeroCCCompiler *c, const char *name,
                                                    bool pointer, ZeroCCSym **local) {
    ZeroCCSym *visible = pointer ? zero_cc_find_local(c, name) : NULL;
    *local = visible && visible->is_static_local ? visible : NULL;
    if (*local) return NULL;
    ZeroCCGlobalVar *global = find_global_var(c, name);
    if (!global) *local = zc_find_static_local(c, name);
    return global;
}

typedef enum {
    ZC_INIT_SELECT_BRACE,
    ZC_INIT_SELECT_FILE,
    ZC_INIT_SELECT_LOCAL,
    ZC_INIT_SELECT_GROUPED_LVALUE,
    ZC_INIT_SELECT_GROUPED_ARROW,
} ZcInitSelectMode;

typedef struct {
    ZeroCCType type;
    size_t end;
    size_t addend;
} ZcInitObjectPath;

/* Read one named-object selector. Ordinary member/index syntax shares
 * this walk; the surrounding initializers still own their parentheses,
 * arithmetic, and compatibility rules for irregular selectors. Return
 * 1 for a selector, 0 for a different token, and -1 for a rejected step. */
static inline int zc_init_object_selector(ZeroCCCompiler *c, ZcInitObjectPath *path,
                                          ZcInitSelectMode mode) {
    if (path->end >= c->lex.token_count) return 0;
    size_t pos = path->end;
    ZeroCCTokType tok = c->lex.tokens[pos].type;
    ZeroCCType *type = &path->type;
    if (tok == TK_LBRACKET) {
        bool strict = mode == ZC_INIT_SELECT_LOCAL || mode == ZC_INIT_SELECT_GROUPED_LVALUE;
        if (mode == ZC_INIT_SELECT_GROUPED_LVALUE && type->tag != TYPE_ARRAY) return -1;
        if (strict && ((type->tag != TYPE_ARRAY && type->tag != TYPE_PTR) || !type->base)) return -1;
        size_t step = type->size > 0 ? type->size : 1;
        if (strict || (type->tag == TYPE_ARRAY && type->base && type->base->size > 0))
            step = type->base->size ? type->base->size : 1;
        size_t save = c->lex.token_pos;
        c->lex.token_pos = pos + 1;
        int64_t index = zero_cc_eval_const_expr(c);
        pos = c->lex.token_pos;
        c->lex.token_pos = save;
        if (pos < c->lex.token_count && c->lex.tokens[pos].type == TK_RBRACKET) pos++;
        else if (strict) return -1;
        path->addend += (size_t)index * step;
        path->end = pos;
        if (type->base) *type = *type->base;
        else if (mode == ZC_INIT_SELECT_FILE) { type->tag = TYPE_INT32; type->size = step; }
        return 1;
    }
    if (tok != TK_DOT && !(tok == TK_ARROW &&
        (mode == ZC_INIT_SELECT_FILE || mode == ZC_INIT_SELECT_GROUPED_ARROW))) return 0;
    pos++;
    if (pos >= c->lex.token_count || c->lex.tokens[pos].type != TK_IDENT) {
        if (mode != ZC_INIT_SELECT_BRACE) return -1;
        path->end = pos;
        return 1;
    }
    const ZeroCCType *record = type;
    if (mode == ZC_INIT_SELECT_FILE || mode == ZC_INIT_SELECT_GROUPED_ARROW) {
        if (record->tag == TYPE_ARRAY && record->base) record = record->base;
        if (tok == TK_ARROW && record->tag == TYPE_PTR && record->base) record = record->base;
    }
    const ZeroCCStructMember *member = NULL;
    if (record->tag == TYPE_STRUCT || record->tag == TYPE_UNION || mode == ZC_INIT_SELECT_LOCAL)
        member = zero_cc_type_find_member_info(record, c->lex.tokens[pos].str_val);
    if (!member || ((mode == ZC_INIT_SELECT_LOCAL || mode == ZC_INIT_SELECT_GROUPED_LVALUE ||
                     mode == ZC_INIT_SELECT_GROUPED_ARROW) &&
                    member->is_bitfield)) {
        if (mode != ZC_INIT_SELECT_BRACE) return -1;
        path->end = pos + 1;
        return 1;
    }
    path->addend += member->offset;
    path->end = pos + 1;
    if (mode == ZC_INIT_SELECT_LOCAL)
        *type = (ZeroCCType){.tag = member->tag, .size = member->size, .base = member->base};
    else
        *type = zc_init_member_value_type(member);
    return 1;
}

/* A named operand of &: consume balanced parentheses interleaved with
 * member and index selectors. Keep pointer arithmetic and arrow syntax out
 * of this lvalue walk. On failure the caller still has its original path. */
static inline bool zc_init_grouped_lvalue_tail(ZeroCCCompiler *c, ZcInitObjectPath *path,
                                               int *groups) {
    ZcInitObjectPath next = *path;
    int depth = *groups;
    for (;;) {
        while (depth > 0 && next.end < c->lex.token_count &&
               c->lex.tokens[next.end].type == TK_RPAREN) {
            depth--;
            next.end++;
        }
        int step = zc_init_object_selector(c, &next, ZC_INIT_SELECT_GROUPED_LVALUE);
        if (step < 0) return false;
        if (step == 0) break;
    }
    if (next.end < c->lex.token_count && c->lex.tokens[next.end].type == TK_ARROW) return false;
    *groups = depth;
    *path = next;
    return true;
}

static inline bool zc_init_grouped_lvalue(ZeroCCCompiler *c, ZcInitObjectPath *path,
                                          int depth) {
    ZcInitObjectPath next = *path;
    if (!zc_init_grouped_lvalue_tail(c, &next, &depth) || depth) return false;
    *path = next;
    return true;
}

static inline int zc_init_open_lvalue_groups(ZeroCCCompiler *c, size_t *pos) {
    int depth = 0;
    while (*pos < c->lex.token_count && c->lex.tokens[*pos].type == TK_LPAREN) {
        depth++;
        (*pos)++;
    }
    return depth;
}

static inline bool zc_init_builtin_integer_type(ZeroCCTokType type) {
    switch (type) {
        case TK_BOOL_KW: case TK_CHAR: case TK_SHORT: case TK_INT: case TK_LONG:
        case TK_SIGNED: case TK_UNSIGNED:
            return true;
        default:
            return false;
    }
}

/* Size probes accept only complete one-token builtin types. Casts can
 * also name a signed or unsigned integer type with its explicit base. */
static inline bool zc_init_builtin_size_at(ZeroCCCompiler *c, size_t pos) {
    if (pos + 3 >= c->lex.token_count || c->lex.tokens[pos].type != TK_SIZEOF ||
        c->lex.tokens[pos + 1].type != TK_LPAREN || c->lex.tokens[pos + 3].type != TK_RPAREN)
        return false;
    ZeroCCTokType type = c->lex.tokens[pos + 2].type;
    return zc_init_builtin_integer_type(type) || type == TK_FLOAT_KW || type == TK_DOUBLE_KW;
}

/* Admit only a resolved fixed-size name or a literal subscript of a
 * named array, with at most one postfix inc/dec for a fixed integer.
 * Size the selected type, so a variable outer bound does not disqualify
 * a fixed row. Only the diagnostics scan may consume a runtime size. */
static inline size_t zc_init_named_size_end(ZeroCCCompiler *c, size_t pos, ZcInitBadOffset *bad) {
    const ZeroCCToken *tokens = c->lex.tokens;
    size_t n = c->lex.token_count;
    if (pos + 3 >= n || tokens[pos].type != TK_SIZEOF ||
        tokens[pos + 1].type != TK_LPAREN || tokens[pos + 2].type != TK_IDENT) return pos;
    const char *name = tokens[pos + 2].str_val;
    const ZeroCCSym *local = zero_cc_find_local(c, name);
    const ZeroCCGlobalVar *global = local ? NULL : find_global_var(c, name);
    const ZeroCCType *type = local ? &local->type : global ? &global->type : NULL;
    if (!type || !type->size) return pos;
    bool maybe_vla = (local && local->is_vla) || zc_type_chain_has_vla(*type);
    size_t close = pos + 3;
    bool indexed = tokens[close].type == TK_LBRACKET;
    if (indexed) {
        if (type->tag != TYPE_ARRAY || !type->base || close + 3 >= n ||
            tokens[close + 1].type != TK_NUM || tokens[close + 1].int_suffix ||
            tokens[close + 2].type != TK_RBRACKET) return pos;
        type = type->base;
        close += 3;
    }
    if (!type->size) return pos;
    size_t operand = pos + 2;
    if (maybe_vla) {
        if (tokens[close].type != TK_RPAREN) return pos;
        int vla_local;
        size_t size = zero_cc_sizeof_ident_size(c, &operand, true, &vla_local, NULL);
        if (operand != close) return pos;
        if (size == SIZE_MAX) {
            if (!bad) return pos;
            *bad = (ZcInitBadOffset){ZC_INIT_BAD_OFFSET_RUNTIME_SIZE, pos};
            return close + 1;
        }
        return indexed && size == type->size && !zc_type_chain_has_vla(*type) ? close + 1 : pos;
    }
    if (tokens[close].type == TK_INC || tokens[close].type == TK_DEC) {
        close++;
        if (close >= n || tokens[close].type != TK_RPAREN ||
            !zero_cc_type_is_integer(type) || type->is_const || type->is_constexpr || type->is_atomic)
            return pos;
        ZeroCCType result = zero_cc_type_of_equality(c, &operand);
        return operand == close && result.size == type->size ? close + 1 : pos;
    }
    if (tokens[close].type != TK_RPAREN) return pos;
    size_t size = zero_cc_sizeof_ident_size(c, &operand, true, NULL, NULL);
    return operand == close && size == type->size ? close + 1 : pos;
}

static inline size_t zc_init_checked_size_end(ZeroCCCompiler *c, size_t pos, ZcInitBadOffset *bad) {
    return zc_init_builtin_size_at(c, pos) ? pos + 4 : zc_init_named_size_end(c, pos, bad);
}

static inline size_t zc_init_builtin_integer_type_end(ZeroCCCompiler *c, size_t pos) {
    const ZeroCCToken *tokens = c->lex.tokens;
    size_t n = c->lex.token_count;
    if (pos >= n || !zc_init_builtin_integer_type(tokens[pos].type)) return pos;
    size_t end = pos + 1;
    if (end < n && (tokens[pos].type == TK_SIGNED || tokens[pos].type == TK_UNSIGNED)) {
        ZeroCCTokType base = tokens[end].type;
        if (base == TK_CHAR || base == TK_SHORT || base == TK_INT || base == TK_LONG) end++;
    }
    return end;
}

static inline size_t zc_init_builtin_integer_cast_end(ZeroCCCompiler *c, size_t pos) {
    if (pos + 2 >= c->lex.token_count || c->lex.tokens[pos].type != TK_LPAREN) return pos;
    size_t close = zc_init_builtin_integer_type_end(c, pos + 1);
    return close > pos + 1 && close < c->lex.token_count && c->lex.tokens[close].type == TK_RPAREN
        ? close + 1 : pos;
}

/* Let the type parser resolve the stride, but only after proving this is
 * a complete cast to a pointer to a builtin integer type. Do not ask it
 * to speculate on arbitrary parenthesized type expressions. */
static inline size_t zc_init_leading_pointer_cast_end(ZeroCCCompiler *c, size_t pos, size_t *stride) {
    const ZeroCCToken *tokens = c->lex.tokens;
    size_t n = c->lex.token_count;
    if (pos + 3 >= n || tokens[pos].type != TK_LPAREN) return pos;
    size_t base = pos + 1;
    if (tokens[base].type == TK_CONST || tokens[base].type == TK_VOLATILE) base++;
    size_t star = zc_init_builtin_integer_type_end(c, base);
    if (star == base || star + 1 >= n || tokens[star].type != TK_STAR ||
        tokens[star + 1].type != TK_RPAREN) return pos;
    size_t type_pos = pos + 1;
    ZeroCCType cast = zero_cc_parse_type_name_at_pos(c, &type_pos);
    if (type_pos == star && zero_cc_type_is_integer(&cast)) {
        *stride = cast.size;
    } else if (type_pos == star + 1 && cast.tag == TYPE_PTR && cast.base &&
               zero_cc_type_is_integer(cast.base)) {
        *stride = cast.base->size;
    } else {
        return pos;
    }
    return *stride ? star + 2 : pos;
}

/* A plain literal or fixed sizeof can prove a positive divisor. Only
 * the diagnostics scan may also consume a recognized runtime size. */
static inline bool zc_init_known_divisor_at(ZeroCCCompiler *c, size_t pos, ZcInitBadOffset *bad) {
    if (pos >= c->lex.token_count) return false;
    const ZeroCCToken *tok = &c->lex.tokens[pos];
    return (tok->type == TK_NUM && !tok->int_suffix && tok->num_val > 0 &&
            tok->num_val <= INT32_MAX) || zc_init_checked_size_end(c, pos, bad) != pos;
}

/* Prove the value of one literal with a leading minus, a grouped
 * plain literal, or one grouped sum/difference of plain literals. */
static inline bool zc_init_small_divisor(ZeroCCCompiler *c, size_t pos, int64_t *out) {
    const ZeroCCToken *tokens = c->lex.tokens;
    size_t n = c->lex.token_count, groups = 0;
    while (pos < n && tokens[pos].type == TK_LPAREN) { pos++; groups++; }
    bool minus = pos < n && tokens[pos].type == TK_MINUS;
    if (minus) pos++;
    if ((!groups && !minus) || pos >= n || tokens[pos].type != TK_NUM || tokens[pos].int_suffix ||
        tokens[pos].num_val < 0 || tokens[pos].num_val > INT32_MAX) return false;
    int64_t value = tokens[pos++].num_val;
    if (minus) value = -value;
    if (groups && !minus && pos < n && (tokens[pos].type == TK_PLUS || tokens[pos].type == TK_MINUS)) {
        ZeroCCTokType op = tokens[pos++].type;
        if (pos >= n || tokens[pos].type != TK_NUM || tokens[pos].int_suffix ||
            tokens[pos].num_val < 0 || tokens[pos].num_val > INT32_MAX) return false;
        int64_t right = tokens[pos++].num_val;
        value += op == TK_PLUS ? right : -right;
    }
    while (groups > 0) {
        if (pos >= n || tokens[pos++].type != TK_RPAREN) return false;
        groups--;
    }
    if (value > INT32_MAX) return false;
    *out = value;
    return true;
}

/* A literal stays zero through unary signs and grouping. Do not fold
 * other divisor expressions in this syntax-only check. */
static inline bool zc_init_zero_divisor_at(ZeroCCCompiler *c, size_t pos) {
    const ZeroCCToken *tokens = c->lex.tokens;
    size_t n = c->lex.token_count, groups = 0;
    for (; pos < n; pos++) {
        ZeroCCTokType type = tokens[pos].type;
        if (type == TK_LPAREN) groups++;
        else if (type != TK_PLUS && type != TK_MINUS) break;
    }
    if (pos >= n || tokens[pos].type != TK_NUM || tokens[pos].num_val ||
        (tokens[pos].int_suffix & 8)) return false;
    while (groups > 0) {
        if (++pos >= n || tokens[pos].type != TK_RPAREN) return false;
        groups--;
    }
    return true;
}

/* Find the end of the integer operand before giving it to the constant
 * evaluator. Do not ask the general evaluator to guess unresolved names
 * or evaluate arbitrary casts, calls or runtime reads. At depth zero, plus/minus
 * after an operand belong to the pointer arithmetic, not the integer. */
static inline bool zc_init_checked_integer_end(ZeroCCCompiler *c, size_t p, bool subscript,
                                               bool named_atoms, size_t *end, bool *reads_local,
                                               ZcInitBadOffset *bad, bool *check_value) {
    size_t groups = 0, runtime = SIZE_MAX;
    bool need_atom = true, saw_division = false;
    for (; p < c->lex.token_count; p++) {
        const ZeroCCToken *tok = &c->lex.tokens[p];
        ZeroCCTokType k = tok->type;
        if (need_atom) {
            if (k == TK_LPAREN) {
                size_t cast_end = named_atoms ? zc_init_builtin_integer_cast_end(c, p) : p;
                if (cast_end != p) p = cast_end - 1;
                else groups++;
                continue;
            }
            if (k == TK_PLUS || k == TK_MINUS) continue;
            if (named_atoms && k == TK_SIZEOF) {
                size_t size_end = zc_init_checked_size_end(c, p, bad);
                if (size_end == p) return false;
                p = size_end - 1;
                need_atom = false;
                continue;
            }
            if (k == TK_IDENT) {
                const ZeroCCSym *local = zero_cc_find_local(c, tok->str_val);
                if ((reads_local || (bad && named_atoms && !subscript)) && local &&
                    !local->type.is_const && !local->type.is_constexpr &&
                    zero_cc_type_is_integer(&local->type)) {
                    if (reads_local) *reads_local = true;
                    else if (runtime == SIZE_MAX) runtime = p;
                    need_atom = false;
                    continue;
                }
                if (!local && zero_cc_find_enum_const(c, tok->str_val)) {
                    need_atom = false;
                    continue;
                }
            }
            if ((k == TK_NUM && (tok->int_suffix & 8) == 0) || k == TK_CHAR_LIT) {
                need_atom = false;
                continue;
            }
        } else {
            if (k == TK_RPAREN && groups) { groups--; continue; }
            bool division = false;
            if (k == TK_SLASH && named_atoms && !subscript) {
                division = zc_init_known_divisor_at(c, p + 1, bad);
                if (!division) {
                    int64_t value = 0;
                    bool known = zc_init_small_divisor(c, p + 1, &value);
                    division = known && (value > 0 || value < -1);
                    if (bad && !division &&
                        ((known && value == 0) || zc_init_zero_divisor_at(c, p + 1))) {
                        *bad = (ZcInitBadOffset){ZC_INIT_BAD_OFFSET_ZERO_DIVISOR, p};
                        division = true;
                    }
                    if (!division && check_value && p + 1 < c->lex.token_count) {
                        ZeroCCTokType next = c->lex.tokens[p + 1].type;
                        /* The same atom scan checks the entire group, builtin cast,
                         * or resolved enum before the typed evaluator sees it. */
                        if (known ? value == -1 : (next == TK_LPAREN || next == TK_IDENT)) {
                            *check_value = true;
                            division = true;
                        }
                    }
                }
            }
            saw_division |= division;
            if (k == TK_STAR || division || ((groups || subscript) && (k == TK_PLUS || k == TK_MINUS))) {
                need_atom = true;
                continue;
            }
            if (!groups && (subscript ? k == TK_RBRACKET :
                            (k == TK_RPAREN || k == TK_PLUS || k == TK_MINUS ||
                             k == TK_COMMA || k == TK_SEMI || k == TK_RBRACE))) {
                /* Local value reads are consumed only in the diagnostic
                 * scan of a complete division operand. Never evaluate them. */
                if (runtime != SIZE_MAX) {
                    if (!saw_division) return false;
                    *bad = (ZcInitBadOffset){ZC_INIT_BAD_OFFSET_RUNTIME_NAME, runtime};
                }
                *end = p;
                return true;
            }
        }
        return false;
    }
    return false;
}

static inline bool zc_init_delta_value(ZeroCCCompiler *c, size_t start, size_t end, bool check_value,
                                      ZCConstVal *out, ZcInitBadOffset *bad) {
    if (!check_value) {
        *out = parse_multiplicative(c, &start);
        return start == end && out->kind == ZC_CV_INT && !out->w128;
    }
    size_t token;
    ZcConstCheckStatus status = zc_eval_bounded_integer_offset(c, start, end, out, &token);
    if (status == ZC_CONST_CHECK_UNSUPPORTED) return false;
    if (status != ZC_CONST_CHECK_OK) {
        if (bad->kind == ZC_INIT_BAD_OFFSET_NONE) {
            ZcInitBadOffsetKind kind = status == ZC_CONST_CHECK_ZERO_DIVISOR ?
                ZC_INIT_BAD_OFFSET_ZERO_DIVISOR : ZC_INIT_BAD_OFFSET_OVERFLOW;
            *bad = (ZcInitBadOffset){kind, token};
        }
        *out = zc_cv_int(0);
    }
    return true;
}

static inline bool zc_init_grouped_delta(ZeroCCCompiler *c, size_t *pos, size_t *offset,
                                        size_t stride, bool named_atoms, ZcInitBadOffset *bad) {
    size_t p = *pos;
    if (p >= c->lex.token_count) return false;
    ZeroCCTokType op = c->lex.tokens[p++].type;
    if (op != TK_PLUS && op != TK_MINUS) return false;
    size_t end;
    bool check_value = false;
    if (!zc_init_checked_integer_end(c, p, false, named_atoms, &end, NULL, NULL,
                                    bad ? &check_value : NULL)) return false;
    ZCConstVal v;
    if (!zc_init_delta_value(c, p, end, check_value, &v, bad)) return false;
    size_t delta = (size_t)v.i * stride;
    *offset += op == TK_MINUS ? -delta : delta;
    *pos = end;
    return true;
}

typedef struct {
    const ZeroCCFunction *symbol;
    size_t end, addend;
} ZcInitSymbolAddr;

/* Recognize a complete symbol address. Indexing selects an object;
 * decay is permitted only if the selected object still has array type. */
static inline bool zc_init_symbol_addr(ZeroCCCompiler *c, size_t pos, bool local_scope,
                                        ZeroCCTokType delimiter, ZcInitSymbolAddr *out,
                                        ZcInitBadOffset *bad) {
    ZcAddrPrefix prefix;
    size_t start = pos;
    pos = zc_skip_addr_prefix(c, pos, &prefix);
    int outer = prefix.gdepth;
    bool has_cast = pos - start > (size_t)outer;
    bool explicit_addr = pos < c->lex.token_count && c->lex.tokens[pos].type == TK_AMP;
    if (prefix.has_non_pointer_cast || (has_cast && !explicit_addr)) return false;
    int inner = 0;
    if (explicit_addr) {
        pos++;
        inner = zc_init_open_lvalue_groups(c, &pos);
    }
    if (pos >= c->lex.token_count || c->lex.tokens[pos].type != TK_IDENT) return false;
    const char *name = c->lex.tokens[pos++].str_val;
    if ((local_scope && zero_cc_find_local(c, name)) || find_global_var(c, name)) return false;
    const ZeroCCFunction *symbol = zero_cc_find_function(c, name);
    if (!symbol || symbol->is_nested || symbol->asm_name[0]) return false;
    bool decay = symbol->is_object && !explicit_addr;
    if (decay && symbol->return_type.tag != TYPE_ARRAY) return false;
    bool grouped = outer || inner;
    bool indexed = false;
    size_t addend = 0;
    ZcInitBadOffset issue = {0};
    const ZeroCCType *type = &symbol->return_type;
    for (;;) {
        zc_close_addr_parens(c, &pos, NULL, explicit_addr ? &inner : &outer);
        if (pos >= c->lex.token_count || c->lex.tokens[pos].type != TK_LBRACKET) break;
        if (!symbol->is_object || type->tag != TYPE_ARRAY ||
            !type->base || !type->base->size) return false;
        size_t end;
        pos++;
        if (!zc_init_checked_integer_end(c, pos, true, false, &end, NULL, NULL, NULL)) return false;
        ZCConstVal index = parse_additive(c, &pos);
        if (pos != end || index.kind != ZC_CV_INT || index.w128 || index.i < 0) return false;
        type = type->base;
        addend += (size_t)index.i * type->size;
        pos++;
        indexed = true;
    }
    if (decay) {
        if (type->tag != TYPE_ARRAY || !type->base || !type->base->size) return false;
        for (;;) {
            zc_close_addr_parens(c, &pos, NULL, &outer);
            if (!zc_init_grouped_delta(c, &pos, &addend, type->base->size, false, NULL)) break;
        }
    } else {
        zc_close_addr_parens(c, &pos, NULL, &outer);
        ZeroCCTokType tail = pos < c->lex.token_count ? c->lex.tokens[pos].type : TK_EOF;
        if (explicit_addr && indexed && !inner && type->size && (tail == TK_PLUS || tail == TK_MINUS)) {
            /* Price the suffix using the selected element or the enclosing
             * pointer cast, while the external symbol remains unresolved. */
            if (!zc_walk_init_addr(c, &pos, 0, outer, 0, &prefix, type->size, &addend, &issue)) return false;
            outer = 0;
        } else if (has_cast) {
            return false;
        }
    }
    if ((!grouped && !indexed && !decay) || outer || inner || pos >= c->lex.token_count ||
        (c->lex.tokens[pos].type != TK_COMMA && c->lex.tokens[pos].type != delimiter)) return false;
    *out = (ZcInitSymbolAddr){symbol, pos, addend};
    *bad = issue;
    return true;
}

static inline ZeroCCDataReloc zc_init_symbol_reloc(const ZcInitSymbolAddr *addr, size_t patch) {
    ZeroCCDataReloc dr = {.data_patch_offset = patch, .target_global_idx = -1,
                          .target_kind = addr->symbol->is_object ? 2 : 3,
                          .target_data_offset = addr->addend};
    snprintf(dr.target_extern_name, sizeof(dr.target_extern_name), "%s", addr->symbol->name);
    return dr;
}

/* &arr->member[i] and &((arr +/- N)->member[i]): array arithmetic
 * uses the record stride until the arrow, then selectors use their own
 * selected type. Leading arithmetic must be grouped before the arrow. */
static inline bool zc_init_array_arrow_head(ZeroCCCompiler *c, ZcInitObjectPath *path,
                                            int *groups) {
    int depth = *groups;
    const ZeroCCType *record = path->type.base;
    if (path->type.tag != TYPE_ARRAY || !record || !record->size ||
        (record->tag != TYPE_STRUCT && record->tag != TYPE_UNION)) return false;
    ZcInitObjectPath next = *path;
    if (depth > 0 && zc_init_grouped_delta(c, &next.end, &next.addend, record->size, false, NULL)) {
        while (zc_init_grouped_delta(c, &next.end, &next.addend, record->size, false, NULL)) {}
        if (next.end >= c->lex.token_count || c->lex.tokens[next.end].type != TK_RPAREN)
            return false;
    }
    while (depth > 0 && next.end < c->lex.token_count &&
           c->lex.tokens[next.end].type == TK_RPAREN) {
        depth--;
        next.end++;
    }
    if (next.end >= c->lex.token_count || c->lex.tokens[next.end].type != TK_ARROW ||
        zc_init_object_selector(c, &next, ZC_INIT_SELECT_GROUPED_ARROW) != 1) return false;
    *groups = depth;
    *path = next;
    return true;
}

static inline bool zc_init_grouped_array_arrow(ZeroCCCompiler *c, ZcInitObjectPath *path,
                                               int depth) {
    ZcInitObjectPath next = *path;
    if (!zc_init_array_arrow_head(c, &next, &depth) ||
        !zc_init_grouped_lvalue(c, &next, depth)) return false;
    *path = next;
    return true;
}

typedef struct {
    ZeroCCGlobalVar *global;
    ZeroCCSym *local;
    size_t end, addend, scale;
} ZcInitNamedAddr;

static inline bool zc_named_addr_ends(ZeroCCCompiler *c, size_t pos, ZeroCCTokType stop) {
    return pos < c->lex.token_count &&
           (c->lex.tokens[pos].type == stop || c->lex.tokens[pos].type == TK_COMMA);
}

/* Leave plain literal offsets on their compatibility paths. Stage
 * checked enum operands, fixed named and builtin type sizes, integer casts, products,
 * known-divisor quotients and grouped arithmetic. */
static inline bool zc_eval_named_integer_offset(ZeroCCCompiler *c, ZcInitObjectPath *path,
                                                const ZcAddrPrefix *prefix, size_t scale,
                                                ZeroCCTokType stop, bool composite_only,
                                                ZcInitBadOffset *bad) {
    size_t end = path->end, addend = path->addend;
    ZcInitBadOffset issue = {0};
    if (!zc_walk_init_addr(c, &end, 0, prefix ? prefix->gdepth : 0, 0, prefix,
                           scale, &addend, &issue) || !zc_named_addr_ends(c, end, stop)) return false;
    size_t groups = 0;
    ZeroCCTokType prev = TK_EOF;
    for (size_t i = path->end; i < end; i++) {
        ZeroCCTokType tok = c->lex.tokens[i].type;
        if (tok == TK_LPAREN) groups++;
        if (tok == TK_RPAREN && groups) groups--;
        bool prev_atom = prev == TK_NUM || prev == TK_CHAR_LIT || prev == TK_IDENT || prev == TK_RPAREN;
        bool group_arithmetic = groups && (tok == TK_PLUS || tok == TK_MINUS) &&
            (!composite_only || prev_atom);
        prev = tok;
        bool integer_cast = tok == TK_LPAREN && zc_init_builtin_integer_cast_end(c, i) != i;
        if (tok != TK_STAR && tok != TK_SLASH && tok != TK_SIZEOF && !integer_cast && !group_arithmetic &&
            (composite_only || tok != TK_IDENT)) continue;
        path->end = end;
        path->addend = addend;
        *bad = issue;
        return true;
    }
    return false;
}

/* The scalar integer fallback loses the address result and can silently
 * substitute an enum for a local read. Diagnose only a complete wrapped
 * named array plus supported arithmetic; do not scan sizeof or conditionals. */
static inline bool zc_wrapped_decay_reads_local(ZeroCCCompiler *c, size_t start) {
    if (start >= c->lex.token_count || c->lex.tokens[start].type != TK_LPAREN) return false;
    ZcAddrPrefix prefix;
    size_t pos = zc_skip_addr_prefix(c, start, &prefix);
    if (prefix.has_non_pointer_cast || pos >= c->lex.token_count ||
        c->lex.tokens[pos].type != TK_IDENT) return false;
    const char *name = c->lex.tokens[pos++].str_val;
    const ZeroCCSym *local = zero_cc_find_local(c, name);
    const ZeroCCGlobalVar *global = local ? NULL : find_global_var(c, name);
    const ZeroCCType *type = local && local->is_static_local ? &local->type :
        (global ? &global->type : NULL);
    if (!type || type->tag != TYPE_ARRAY) return false;
    bool reads_local = false;
    for (;;) {
        zc_close_addr_parens(c, &pos, NULL, &prefix.gdepth);
        if (pos >= c->lex.token_count) return false;
        ZeroCCTokType tok = c->lex.tokens[pos].type;
        if (tok != TK_PLUS && tok != TK_MINUS) break;
        if (!zc_init_checked_integer_end(c, pos + 1, false, false, &pos, &reads_local, NULL, NULL)) return false;
    }
    return reads_local && !prefix.gdepth && zc_named_addr_ends(c, pos, TK_SEMI);
}

typedef enum {
    ZC_INIT_NAMED_BRACE,
    ZC_INIT_NAMED_BLOCK,
    ZC_INIT_NAMED_FILE,
} ZcInitNamedScope;

typedef struct {
    ZcAddrPrefix prefix;
    ZeroCCGlobalVar *global;
    ZeroCCSym *local;
    const ZeroCCType *type;
    const char *name;
    size_t end;
    int lvalue_groups;
    bool wrapped, address_of;
} ZcInitNamedHead;

/* Resolve exactly one static-object head. Block scalars prefer static
 * locals, pointer brace leaves prefer the visible block static, and file
 * scalars use globals only. Offset routes retain their own automatic
 * shadow, grouping and delimiter rules. */
static inline bool zc_init_named_head(ZeroCCCompiler *c, size_t start,
                                      ZcInitNamedScope scope, ZcInitNamedHead *head) {
    head->wrapped = c->lex.tokens[start].type == TK_LPAREN;
    size_t pos = zc_skip_addr_prefix(c, start, &head->prefix);
    if (head->prefix.has_non_pointer_cast || pos >= c->lex.token_count) return false;
    head->address_of = c->lex.tokens[pos].type == TK_AMP;
    if (head->address_of) {
        if (head->prefix.n == (int)(sizeof(head->prefix.scale) / sizeof(head->prefix.scale[0])))
            return false;
        pos++;
        head->lvalue_groups = zc_init_open_lvalue_groups(c, &pos);
    }
    if (pos >= c->lex.token_count || c->lex.tokens[pos].type != TK_IDENT) return false;
    head->name = c->lex.tokens[pos].str_val;
    if (strlen(head->name) >= 128) return false; /* keep legacy lookup for long names */
    if (scope == ZC_INIT_NAMED_BRACE) {
        head->global = zc_init_brace_storage(c, head->name, true, &head->local);
    } else {
        if (scope == ZC_INIT_NAMED_BLOCK) head->local = zc_find_static_local(c, head->name);
        head->global = head->local ? NULL : find_global_var(c, head->name);
    }
    head->type = head->local ? &head->local->type : head->global ? &head->global->type : NULL;
    head->end = pos + 1;
    return head->type != NULL;
}

/* The file scalar compatibility route can silently skip an unrecognized
 * parenthesized member address. Diagnose the known integer-minus-array
 * shape before that route, without evaluating either operand. */
static inline bool zc_init_reversed_member_offset(ZeroCCCompiler *c, size_t start,
                                                   ZcInitBadOffset *bad, size_t *end) {
    const ZeroCCToken *tokens = c->lex.tokens;
    size_t n = c->lex.token_count;
    size_t pos = start;
    int groups = zc_init_open_lvalue_groups(c, &pos);
    if (pos >= n || tokens[pos++].type != TK_AMP) return false;
    size_t op;
    do {
        if (pos >= n || tokens[pos++].type != TK_LPAREN) return false;
        groups++;
    } while (!zc_init_checked_integer_end(c, pos, false, false, &op, NULL, NULL, NULL));
    if (op + 2 >= n || tokens[op].type != TK_MINUS || tokens[op + 1].type != TK_IDENT ||
        tokens[op + 2].type != TK_RPAREN) return false;
    const ZeroCCGlobalVar *global = find_global_var(c, tokens[op + 1].str_val);
    if (!global || global->type.tag != TYPE_ARRAY || !global->type.base ||
        (global->type.base->tag != TYPE_STRUCT && global->type.base->tag != TYPE_UNION)) return false;
    pos = op + 2;
    zc_close_addr_parens(c, &pos, NULL, &groups);
    if (pos + 1 >= n || tokens[pos].type != TK_ARROW || tokens[pos + 1].type != TK_IDENT) return false;
    /* Synchronize with the normal scalar initializer delimiter, ignoring
     * grouping and subscript contents. Do not materialize an address. */
    int brackets = 0;
    for (pos += 2; pos < n; pos++) {
        ZeroCCTokType tok = tokens[pos].type;
        if (!groups && !brackets && zc_named_addr_ends(c, pos, TK_SEMI)) {
            *bad = (ZcInitBadOffset){ZC_INIT_BAD_OFFSET_INTEGER_MINUS_POINTER, op};
            *end = pos;
            return true;
        }
        if (tok == TK_LPAREN) groups++;
        else if (tok == TK_RPAREN && groups) groups--;
        else if (tok == TK_LBRACKET) brackets++;
        else if (tok == TK_RBRACKET && brackets) brackets--;
        else if (tok == TK_SEMI || tok == TK_LBRACE || tok == TK_RBRACE || tok == TK_EOF ||
                 tok == TK_RPAREN || tok == TK_RBRACKET) break;
    }
    return false;
}

/* Scan complete address offsets without evaluating them. Leave
 * unsupported syntax to the caller. */
static inline bool zc_init_scan_offset_end(ZeroCCCompiler *c, size_t pos, int groups,
                                           ZeroCCTokType stop, ZcInitBadOffset *bad, size_t *end) {
    ZcInitBadOffset issue = *bad;
    for (;;) {
        zc_close_addr_parens(c, &pos, NULL, &groups);
        if (pos >= c->lex.token_count) return false;
        ZeroCCTokType tok = c->lex.tokens[pos].type;
        if (tok != TK_PLUS && tok != TK_MINUS) break;
        /* Recognize neighboring checked operands without evaluating them. */
        bool check_value = false;
        if (!zc_init_checked_integer_end(c, pos + 1, false, true, &pos, NULL, &issue, &check_value))
            return false;
    }
    if (groups || !zc_named_addr_ends(c, pos, stop)) return false;
    *bad = issue;
    *end = pos;
    return true;
}

/* Complete a selected object through the existing lvalue and offset walks. */
static inline bool zc_eval_named_lvalue(ZeroCCCompiler *c, const ZcInitNamedHead *head,
                                        ZcInitNamedScope scope, ZeroCCTokType stop,
                                        ZcInitNamedAddr *out, ZcInitBadOffset *bad) {
    bool brace = scope == ZC_INIT_NAMED_BRACE, file = scope == ZC_INIT_NAMED_FILE;
    const ZcAddrPrefix *prefix = head->wrapped ? &head->prefix : NULL;
    int groups = prefix ? prefix->gdepth : 0;
    ZcInitObjectPath path = {.type = *head->type, .end = head->end};
    if (!zc_init_grouped_lvalue(c, &path, head->lvalue_groups)) return false;
    size_t scale = path.type.size ? path.type.size : 1;
    ZcInitObjectPath literal = path;
    bool closed = !prefix || zc_walk_brace_addr(c, &literal.end, 0, groups, 0,
                                                 prefix, scale, &literal.addend);
    if (closed && zc_named_addr_ends(c, literal.end, stop)) {
        if (prefix && (file || brace)) return false;
        path = literal;
    } else {
        const ZeroCCSym *visible = zero_cc_find_local(c, head->name);
        if (visible && visible != head->local) return false;
        if (!zc_eval_named_integer_offset(c, &path, prefix, scale, stop, file || (brace && prefix), bad)) {
            ZcInitBadOffset issue = {0};
            if (!zc_init_scan_offset_end(c, path.end, groups, stop, &issue, &path.end) ||
                issue.kind != ZC_INIT_BAD_OFFSET_RUNTIME_NAME) return false;
            *bad = issue;
        }
    }
    *out = (ZcInitNamedAddr){head->global, head->local, path.end, path.addend, scale};
    return true;
}

/* Only named arrays decay here. The literal brace/block route keeps
 * its existing shadow policy and the checked route keeps its own. */
static inline bool zc_eval_named_array_decay(ZeroCCCompiler *c, const ZcInitNamedHead *head,
                                              ZcInitNamedScope scope, ZeroCCTokType stop,
                                              ZcInitNamedAddr *out, ZcInitBadOffset *bad, size_t *bad_end) {
    bool file = scope == ZC_INIT_NAMED_FILE, block = scope == ZC_INIT_NAMED_BLOCK;
    bool literal_route = !file && (!block || head->wrapped);
    const ZeroCCType *type = head->type;
    if (type->tag != TYPE_ARRAY || !type->base) return false;
    const ZeroCCSym *visible = zero_cc_find_local(c, head->name);
    bool shadowed = visible && visible != head->local;
    size_t scale = type->base->size ? type->base->size : 1;
    size_t end = head->end, addend = 0;
    int groups = head->prefix.gdepth;
    if (literal_route && (!shadowed || (!block && head->wrapped)) &&
        zc_walk_brace_addr(c, &end, 0, groups, 0, &head->prefix, scale, &addend) &&
        zc_named_addr_ends(c, end, stop)) {
        *out = (ZcInitNamedAddr){head->global, head->local, end, addend, scale};
        return true;
    }
    ZcInitObjectPath path = {.type = *type->base, .end = head->end};
    if (shadowed) return false;
    if ((!file || head->wrapped) && zc_eval_named_integer_offset(c, &path, &head->prefix, scale, stop, file, bad)) {
        *out = (ZcInitNamedAddr){head->global, head->local, path.end, path.addend, scale};
        return true;
    }
    (void)zc_init_scan_offset_end(c, head->end, groups, stop, bad, bad_end);
    return false;
}

static inline bool zc_eval_named_static_address(ZeroCCCompiler *c, size_t start,
                                                 ZcInitNamedScope scope, ZeroCCTokType stop,
                                                 ZcInitNamedAddr *out, bool *address_of,
                                                 ZcInitBadOffset *bad, size_t *bad_end) {
    ZcInitNamedHead head = {0};
    if (!zc_init_named_head(c, start, scope, &head)) return false;
    if (!head.address_of) return zc_eval_named_array_decay(c, &head, scope, stop, out, bad, bad_end);
    if (!zc_eval_named_lvalue(c, &head, scope, stop, out, bad)) return false;
    *address_of = true;
    return true;
}

typedef struct {
    ZcInitNamedAddr addr;
    const ZeroCCFunction *external;
} ZcInitLeadingAddr;

/* Recognize leading addition to a named static or external array or its explicit
 * element address with the same checked grammar as a trailing offset.
 * Addition commutes; subtraction does not. Literal element selection
 * uses the common typed selector before subsequent pointer scaling. */
static inline bool zc_eval_leading_named_sum(ZeroCCCompiler *c, size_t start,
                                            ZeroCCTokType stop, ZcInitLeadingAddr *out,
                                            ZcInitBadOffset *bad) {
    const ZeroCCToken *tokens = c->lex.tokens;
    size_t n = c->lex.token_count;
    int groups = 0;
    size_t op = start;
    bool check_value;
    ZcInitBadOffset issue;
    for (;;) {
        check_value = false;
        issue = (ZcInitBadOffset){0};
        if (zc_init_checked_integer_end(c, start, false, true, &op, NULL, NULL, &check_value) &&
            tokens[op].type == TK_PLUS) break;
        if (zc_init_checked_integer_end(c, start, false, true, &op, NULL, &issue, &check_value) &&
            issue.kind == ZC_INIT_BAD_OFFSET_RUNTIME_NAME && tokens[op].type == TK_PLUS) break;
        if (start >= n || tokens[start].type != TK_LPAREN || groups == 24 ||
            zc_init_builtin_integer_cast_end(c, start) != start) return false;
        start++;
        groups++;
    }
    size_t pos = op + 1;
    int operand_groups = 0;
    size_t cast_stride = 0;
    while (pos < n && tokens[pos].type == TK_LPAREN) {
        size_t stride = 0;
        size_t cast_end = zc_init_leading_pointer_cast_end(c, pos, &stride);
        if (cast_end != pos) {
            if (!cast_stride) cast_stride = stride;
            pos = cast_end;
        } else {
            pos++;
            operand_groups++;
        }
    }
    bool explicit_addr = pos < n && tokens[pos].type == TK_AMP;
    int lvalue_groups = 0;
    if (explicit_addr) {
        pos++;
        lvalue_groups = zc_init_open_lvalue_groups(c, &pos);
    }
    if (pos >= n || tokens[pos].type != TK_IDENT) return false;
    const char *name = tokens[pos++].str_val;
    ZeroCCSym *local = zero_cc_find_local(c, name);
    if ((local && !local->is_static_local) || strlen(name) >= 128) return false;
    ZeroCCGlobalVar *global = local ? NULL : find_global_var(c, name);
    const ZeroCCFunction *external = local || global ? NULL : zero_cc_find_function(c, name);
    if (external && (!external->is_object || external->is_nested || external->asm_name[0])) return false;
    const ZeroCCType *type = local ? &local->type : (global ? &global->type :
        (external ? &external->return_type : NULL));
    if (!type || type->tag != TYPE_ARRAY || !type->base || !type->base->size) return false;
    size_t scale = type->base->size, addend = 0;
    if (explicit_addr) {
        zc_close_addr_parens(c, &pos, NULL, &lvalue_groups);
        if (pos + 2 >= n || tokens[pos].type != TK_LBRACKET ||
            tokens[pos + 1].type != TK_NUM || tokens[pos + 1].int_suffix ||
            tokens[pos + 1].num_val < 0 || tokens[pos + 2].type != TK_RBRACKET) return false;
        ZcInitObjectPath path = {.type = *type, .end = pos};
        if (zc_init_object_selector(c, &path, ZC_INIT_SELECT_GROUPED_LVALUE) != 1)
            return false;
        pos = path.end;
        addend = path.addend;
        scale = path.type.size;
        zc_close_addr_parens(c, &pos, NULL, &lvalue_groups);
        if (lvalue_groups || !scale) return false;
    }
    if (cast_stride) {
        /* The cast must apply to the address before the leading addition.
         * A grouped RHS containing its own arithmetic stays separate. */
        zc_close_addr_parens(c, &pos, NULL, &operand_groups);
        if (operand_groups) return false;
        scale = cast_stride;
    } else {
        groups += operand_groups;
    }
    if (issue.kind == ZC_INIT_BAD_OFFSET_RUNTIME_NAME) {
        if (!zc_init_scan_offset_end(c, pos, groups, stop, &issue, &pos)) return false;
    } else {
        ZCConstVal amount;
        if (!zc_init_delta_value(c, start, op, check_value, &amount, &issue)) return false;
        addend += (size_t)amount.i * scale;
        if (!zc_walk_init_addr(c, &pos, 0, groups, 0, NULL, scale, &addend, &issue) ||
            !zc_named_addr_ends(c, pos, stop)) return false;
    }
    *bad = issue;
    *out = (ZcInitLeadingAddr){{global, local, pos, addend, scale}, external};
    return true;
}

/* For a cast of the whole grouped sum, stage the inner address up to
 * the cast operand's exact close. That address has already been scaled
 * by its own pointer type; use the outer cast only for later offsets. */
static inline bool zc_eval_leading_named_offset(ZeroCCCompiler *c, size_t start,
                                                ZeroCCTokType stop, ZcInitLeadingAddr *out,
                                                ZcInitBadOffset *bad) {
    if (zc_eval_leading_named_sum(c, start, stop, out, bad)) return true;

    const ZeroCCToken *tokens = c->lex.tokens;
    size_t n = c->lex.token_count;
    int groups = 0;
    while (start < n && tokens[start].type == TK_LPAREN && !zero_cc_tok_is_type_start(c, start + 1)) {
        if (groups == 24) return false;
        groups++;
        start++;
    }
    size_t scale = 0;
    for (;;) {
        size_t stride = 0;
        size_t next = zc_init_leading_pointer_cast_end(c, start, &stride);
        if (next == start) break;
        if (!scale) scale = stride;
        start = next;
    }
    if (!scale || start >= n || tokens[start].type != TK_LPAREN) return false;
    ZcInitLeadingAddr inner;
    ZcInitBadOffset issue = {0};
    if (!zc_eval_leading_named_sum(c, start + 1, TK_RPAREN, &inner, &issue) ||
        tokens[inner.addr.end].type != TK_RPAREN) return false;
    size_t end = inner.addr.end + 1;
    if (issue.kind == ZC_INIT_BAD_OFFSET_RUNTIME_NAME) {
        if (!zc_init_scan_offset_end(c, end, groups, stop, &issue, &end)) return false;
    } else if (!zc_walk_init_addr(c, &end, 0, groups, 0, NULL, scale, &inner.addr.addend, &issue) ||
               !zc_named_addr_ends(c, end, stop)) return false;
    *bad = issue;
    inner.addr.end = end;
    inner.addr.scale = scale;
    *out = inner;
    return true;
}

/* Resolve a grouped address or direct record-array arrow against the
 * caller's selected storage. Other direct operands keep their own rules. */
static inline bool zc_init_named_grouped_addr(ZeroCCCompiler *c, ZeroCCGlobalVar *global,
                                              ZeroCCSym *local, size_t end, int groups,
                                              ZcInitNamedAddr *out) {
    if (!global && !local) return false;
    ZcInitObjectPath path = {.type = local ? local->type : global->type, .end = end};
    if (!(groups && zc_init_grouped_lvalue(c, &path, groups)) &&
        !zc_init_grouped_array_arrow(c, &path, groups)) return false;
    *out = (ZcInitNamedAddr){global, local, path.end, path.addend,
                           path.type.size ? path.type.size : 1};
    return true;
}

/* Recognize a checked integer operand before the array name. Only
 * addition commutes, and the group must close before the arrow. */
static inline bool zc_init_commuted_array_name(ZeroCCCompiler *c, size_t start, size_t *name) {
    size_t end;
    if (!zc_init_checked_integer_end(c, start, false, false, &end, NULL, NULL, NULL) || end + 2 >= c->lex.token_count ||
        c->lex.tokens[end].type != TK_PLUS || c->lex.tokens[end + 1].type != TK_IDENT ||
        c->lex.tokens[end + 2].type != TK_RPAREN) return false;
    *name = end + 1;
    return true;
}

/* Resolve recorded storage once, then select a member lvalue. With &,
 * handle only the commuted spelling here. With decay, require an array
 * member so a scalar or pointer load never becomes a symbolic address. */
static inline bool zc_init_member_pointer(ZeroCCCompiler *c, size_t start, bool allow_local,
                                          bool address_of, ZcInitNamedAddr *out) {
    size_t p = start;
    if (address_of) {
        if (p >= c->lex.token_count || c->lex.tokens[p].type != TK_AMP) return false;
        p++;
    }
    int groups = zc_init_open_lvalue_groups(c, &p);
    size_t left = p;
    bool commuted = groups && zc_init_commuted_array_name(c, left, &p);
    if ((address_of && !commuted) || p + 1 >= c->lex.token_count ||
        c->lex.tokens[p].type != TK_IDENT || (!groups && c->lex.tokens[p + 1].type != TK_ARROW))
        return false;
    const char *name = c->lex.tokens[p].str_val;
    ZeroCCSym *local = allow_local ? zero_cc_find_local(c, name) : NULL;
    if (local && !local->is_static_local) return false;
    ZeroCCGlobalVar *global = local ? NULL : find_global_var(c, name);
    if (!local && !global) return false;
    ZcInitObjectPath path = {.type = local ? local->type : global->type, .end = p + 1};
    if (commuted) {
        if (path.type.tag != TYPE_ARRAY || !path.type.base || !path.type.base->size) return false;
        ZCConstVal v = parse_multiplicative(c, &left);
        if (left + 1 != p || v.kind != ZC_CV_INT || v.w128) return false;
        path.addend = (size_t)v.i * path.type.base->size;
    }
    if (!zc_init_array_arrow_head(c, &path, &groups) ||
        !zc_init_grouped_lvalue_tail(c, &path, &groups)) return false;
    if (address_of ? groups != 0 : (path.type.tag != TYPE_ARRAY || !path.type.base)) return false;
    size_t scale = address_of ? path.type.size : path.type.base->size;
    if (!scale) return false;
    /* Inner offsets have the element scale. Leave outside offsets to
     * the caller: an outer cast can have changed their scale. */
    while (groups > 0) {
        size_t before = path.end;
        zc_addr_const_offset(c, &path.end, scale, &path.addend);
        if (path.end != before) continue;
        if (path.end >= c->lex.token_count || c->lex.tokens[path.end].type != TK_RPAREN)
            return false;
        groups--;
        path.end++;
    }
    *out = (ZcInitNamedAddr){global, local, path.end, path.addend, scale};
    return true;
}

static inline bool zc_init_finish_member_pointer(ZeroCCCompiler *c, ZcInitNamedAddr *d,
                                               ZeroCCTokType delimiter) {
    for (;;) {
        size_t before = d->end;
        zc_addr_const_offset(c, &d->end, d->scale, &d->addend);
        if (d->end == before) break;
    }
    if (d->end >= c->lex.token_count) return false;
    ZeroCCTokType t = c->lex.tokens[d->end].type;
    return t == TK_COMMA || t == delimiter;
}

/* Sprint 854: a scalar static local retains its destination-scale rule
 * for arithmetic after priced selectors. */
static inline bool zc_static_ptr_steps(ZeroCCCompiler *c, ZeroCCType cur,
                                       size_t scale, bool allow_steps, int64_t *addend) {
    ZcInitObjectPath path = {.type = cur, .end = c->lex.token_pos};
    for (;;) {
        if (allow_steps) {
            int step = zc_init_object_selector(c, &path, ZC_INIT_SELECT_LOCAL);
            if (step < 0) return false;
            if (step > 0) continue;
        }
        size_t before = path.end;
        zc_addr_const_offset(c, &path.end, scale, &path.addend);
        if (path.end == before) break;
    }
    c->lex.token_pos = path.end;
    *addend = (int64_t)path.addend;
    return true;
}

#endif /* ZERO_CC_PARSER_INIT_ADDR_PREFIX_H */
