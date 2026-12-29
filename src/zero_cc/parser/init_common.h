/* Shared aggregate-initializer designator engine - declaration header (Sprint 114 Tier C: implementation
 * moved to init_common.c; consumers link the single copy). */
#ifndef ZERO_CC_PARSER_INIT_COMMON_H
#define ZERO_CC_PARSER_INIT_COMMON_H

#include "zero_cc/parser/parser.h"
#include "zero_cc/parser/const_eval.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/types/emit_helpers.h"

void zc_record_static_init_reloc(ZeroCCCompiler *c, const ZeroCCDataReloc *edge);
bool zc_file_address_init(ZeroCCCompiler *c, size_t patch_offset, size_t width, bool function_decl);

typedef struct {
    size_t offset;
    int global_index;
} ZcInitCompoundStorage;

bool zc_materialize_brace_compound(ZeroCCCompiler *c, ZeroCCType type, const char *name,
                                   size_t brace_token, ZcInitCompoundStorage *out);
size_t zc_compound_suffix_offset(ZeroCCCompiler *c, ZeroCCType *type);
void zc_record_compound_address(ZeroCCCompiler *c, ZcInitCompoundStorage storage,
                                size_t addend, size_t patch);


/* Sprint 932: one union crossed by an initializer element's designator
 * or positional path.  `id` identifies the union (its member table, or
 * the first flattened member of an anonymous union group), `off`/`size`
 * locate it in the outermost aggregate, and `child` is the member of
 * that union the element initializes (-2 for a whole-union value).
 * C11 6.7.9p19: when the initialized member of a union changes, the
 * union is reinitialized, so subobjects not explicitly initialized by
 * the new member read as zero instead of keeping the old member's
 * bytes.  Both brace-init walkers track the active child per union
 * and zero the union region on a switch. */
typedef struct {
    const void *id;
    size_t off;
    size_t size;
    int64_t child;
} ZcUnionCrossing;

typedef struct {
    size_t abs_off;      /* absolute byte offset of the value target */
    ZeroCCType val_type; /* type of the value target (aggregate or scalar) */
    bool is_scalar;      /* value target is a scalar leaf (grouping braces transparent) */
    size_t scalar_sz;    /* store width for a scalar value (1/2/4/8) */
    bool is_bitfield;    /* value target is a bitfield member */
    uint8_t bit_offset;  /* bit offset within the storage unit */
    uint8_t bit_width;   /* bit width of the bitfield */
    size_t local_leaf;   /* leaf index within an aggregate target (elided braces) */
    size_t leaf_idx;     /* leaf index (in the level) of the target start */
    bool in_member;      /* target is inside a struct/union member */
    size_t advance;      /* leaves consumed in this level by one value/sub-list */
    size_t arr_ctx_off;  /* start of the enclosing char array (string fills) */
    size_t arr_ctx_size; /* its size in bytes (0 = not a char-array context) */
    ZcUnionCrossing unions[16]; /* unions crossed to reach this target */
    size_t union_count;
} ZcInitTarget;

/* A designation resets the next leaf, even when it moves backward. */
static inline void zc_init_advance_cursor(size_t *cursor, bool designated,
                                          const ZcInitTarget *target, size_t leaves) {
    if (cursor) *cursor = (designated ? target->leaf_idx : *cursor) + leaves;
}

/* Active-member tracker shared by one whole brace initializer (nested
 * sub-lists included).  Applying a target's crossings records each
 * union's newly initialized member and reports the regions that must
 * be zeroed first because the member switched. */
typedef struct {
    ZcUnionCrossing *entries;
    size_t count;
    size_t cap;
} ZcUnionTracker;

typedef struct {
    size_t off;
    size_t size;
} ZcUnionZero;

void zc_union_tracker_init(ZcUnionTracker *tr);
void zc_union_tracker_free(ZcUnionTracker *tr);
void zc_union_tracker_apply(ZcUnionTracker *tr, const ZcInitTarget *tgt,
                            ZcUnionZero *zeros, size_t *zero_count);
/* Record a whole-union value (brace sub-list or object copy) at `off`;
 * a later member designator then counts as a switch and re-zeroes. */
void zc_union_tracker_apply_whole(ZcUnionTracker *tr, const ZeroCCType *type,
                                  size_t off, ZcUnionZero *zeros,
                                  size_t *zero_count);
/* Append the union crossings of the positional leaf `cursor` within
 * `type` at `base_off` (elided-brace scalar into an aggregate target). */
void zc_global_zero_unions(ZeroCCCompiler *c, uint8_t *buf, size_t buf_cap,
                           size_t data_patch_off, const ZcUnionZero *zeros,
                           size_t zero_count);
void zc_global_apply_union_switch(ZeroCCCompiler *c, ZcUnionTracker *tracker,
                                  ZcInitTarget *tgt, bool value_is_brace,
                                  uint8_t *buf, size_t buf_cap,
                                  size_t data_patch_off);
void zc_global_apply_union_whole(ZeroCCCompiler *c, ZcUnionTracker *tracker,
                                 const ZeroCCType *type, size_t off,
                                 uint8_t *buf, size_t buf_cap,
                                 size_t data_patch_off);
void zc_init_collect_member_crossings(const ZeroCCType *type, size_t member,
                                      size_t abs_off, ZcInitTarget *tgt);
void zc_init_collect_positional_crossings(const ZeroCCType *type, size_t cursor,
                                          size_t base_off, ZcInitTarget *tgt);

const ZeroCCType *zc_init_object_type(ZeroCCCompiler *c, const char *name);

bool zc_probe_clit_init(ZeroCCCompiler *c, size_t pos, size_t *out_clit_type_pos, size_t *out_brace_pos);
ZeroCCType zc_init_member_value_type(const ZeroCCStructMember *m);
bool zc_init_member_leaf_count(const ZeroCCStructMember *m, size_t *out);
size_t zc_init_member_leaf_start(const ZeroCCType *st, size_t mi);
bool zc_init_resolve_positional(const ZeroCCType *t, size_t *cursor, size_t base_off, size_t fam_bytes, ZcInitTarget *out, const ZeroCCToken *tok, size_t tok_pos, size_t tok_count);
void zc_init_descend_elided(ZeroCCCompiler *c, ZcInitTarget *out);
bool zc_init_conditional_ptr(ZeroCCCompiler *c, const ZcInitTarget *tgt, const ZeroCCType *obj,
                             size_t patch);
bool zc_init_scalar_conditional_ptr(ZeroCCCompiler *c, size_t patch);
void zc_init_record_const_ptr(ZeroCCCompiler *c, const uint8_t *ptr, size_t patch);
void zc_init_copy_compound(ZeroCCCompiler *c, uint8_t *buf, size_t buf_cap, size_t data_off,
                           const ZcInitTarget *tgt, size_t src, size_t size);
bool zc_init_parse_designators(ZeroCCCompiler *c, size_t *pos, const ZeroCCType *obj_type, size_t base_off, ZcInitTarget *tgt, bool *has_desig, bool *is_range, int64_t *lo, int64_t *hi, size_t *step);
double zc_fp_negate(double v);
double zc_eval_const_fp_multiplicative(ZeroCCCompiler *c);
double zc_eval_const_fp_additive(ZeroCCCompiler *c);
double zero_cc_eval_const_expr_float(ZeroCCCompiler *c);
bool zc_encode_complex_init(ZeroCCCompiler *c, const ZeroCCType *type, uint8_t *dst, size_t dst_cap);
/* Write an 80-bit extended value (64-bit significand + sign/exponent)
 * into a 16-byte slot; shared by the initializer encoders. */
static inline void zc_write_ext80(uint8_t *buf, size_t off, size_t cap, uint64_t sig, uint64_t se) {
    if (off > cap || cap - off < 16) return;
    for (unsigned i = 0; i < 8; i++) buf[off + i] = (uint8_t)(sig >> (8 * i));
    for (unsigned i = 0; i < 8; i++) buf[off + 8 + i] = (uint8_t)(se >> (8 * i));
}
/* Infer the outer element count of a braced list with index designators.
 * Returns zero for a positional-only list or on failure. */
size_t zc_init_value_operand(ZeroCCCompiler *c, size_t pos);
size_t zc_measure_designated_array(ZeroCCCompiler *c, ZeroCCType *elem, size_t brace_pos);
size_t zc_measure_fam_init_bytes(ZeroCCCompiler *c, const ZeroCCType *st);
bool zc_probe_cast_amp(ZeroCCCompiler *c);
void zero_cc_emit_brace_init_global(ZeroCCCompiler *c, ZeroCCType obj_type, uint8_t *buf, size_t buf_off, size_t buf_cap, size_t data_patch_off, size_t *cursor, size_t fam_bytes);
bool zero_cc_static_local_register(ZeroCCCompiler *c, ZeroCCSym *sym);
bool zero_cc_static_local_patch_init(ZeroCCCompiler *c, ZeroCCSym *sym);

/* Diagnose a certainly non-constant initializer of static storage, starting at
 * the current token; consumes nothing. */
void zc_check_static_init(ZeroCCCompiler *c, bool in_block);
/* __float128 static-initializer patterns (quad model): exact
 * binary128 bits for a double value (zc_quad_from_double), a single
 * literal token (zc_quad_bits_from_token), or the constant
 * expression at the token cursor, folded with C typing semantics
 * by the typed quad folder (zc_quad_const_bits: 1 = pattern filled
 * and the expression's tokens consumed; 0 = not a foldable constant
 * expression, token cursor restored). */
void zc_quad_from_double(double dv, uint64_t *lo_out, uint64_t *hi_out);
int zc_quad_bits_from_token(const ZeroCCToken *t, uint64_t *lo_out, uint64_t *hi_out);
int zc_quad_const_bits(ZeroCCCompiler *c, uint64_t *lo_out, uint64_t *hi_out);
bool zc_init_target_is_ext80(ZeroCCCompiler *c, const ZcInitTarget *target);
bool zc_init_target_is_quad(ZeroCCCompiler *c, const ZcInitTarget *target);
bool zc_ext80_narrow_const(ZeroCCCompiler *c, const ZeroCCType *dst, uint64_t *lo, uint64_t *hi);
int zc_ext80_const_bits(ZeroCCCompiler *c, uint64_t *sig, uint64_t *se);
/* C23 decimal static-initializer patterns: the BID pattern (in
 * lo_out/hi_out; hi_out is 0 for _Decimal32/64) of the constant
 * expression at the token cursor for the given decimal width
 * (32/64/128), folded with C typing semantics by the typed decimal
 * folder (zc_dec_const_bits: 1 = pattern filled and the
 * expression's tokens consumed; 0 = not foldable, cursor restored). */
int zc_dec_const_bits(ZeroCCCompiler *c, int width, uint64_t *lo_out, uint64_t *hi_out);
void zc_dec_bits_from_double(int width, double dv, uint64_t *lo_out, uint64_t *hi_out);

static inline size_t zc_init_base_leaf_count(const ZeroCCType *t) {
    if (!t) return 1;
    if (t->tag == TYPE_ARRAY) {
        if (!t->base || t->array_len == 0) return 1;
        return t->array_len * zc_init_base_leaf_count(t->base);
    }
    if (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) {
        size_t n = 0;
        for (size_t i = 0; i < t->member_count; i++) {
            const ZeroCCStructMember *m = &t->members[i];
            if (m->is_flexible) continue;
            if (m->tag == TYPE_ARRAY && m->base && m->base->size > 0) {
                n += (m->size / m->base->size) * zc_init_base_leaf_count(m->base);
            } else if (m->tag == TYPE_STRUCT || m->tag == TYPE_UNION) {
                n += m->base ? zc_init_base_leaf_count(m->base) : 1;
            } else {
                n++;
            }
        }
        return n ? n : 1;
    }
    return 1;
}

#endif /* ZERO_CC_PARSER_INIT_COMMON_H */
