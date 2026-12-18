/* Fixed AAPCS-VFP argument shapes shared by call and parameter lowering. */
#ifndef ZERO_CC_A32_VFP_GROUPS_H
#define ZERO_CC_A32_VFP_GROUPS_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/abi32.h"
#include "zero_cc/ir/lowering/call_fp_slots.h"

typedef enum { A32_VFP_NONE, A32_VFP_SCALAR, A32_VFP_HALF, A32_VFP_COMPLEX, A32_VFP_OBJECT } A32VfpKind;
typedef struct {
    A32VfpKind kind;
    unsigned units;     /* number of contiguous registers, not independent args */
    unsigned words;     /* S unit = 1, D unit = 2 */
    unsigned align;     /* S-lane start alignment */
} A32VfpShape;

static inline A32VfpShape zc_a32_vfp_shape(const ZeroCCType *t) {
    if (t->is_long_double || t->is_decimal || t->is_float128)
        return (A32VfpShape){0};
    /* Sprint 742: __bf16 rides one S lane like _Float16; excluding it
     * forced the legacy placement whose raw callee receive dropped it. */
    if (t->is_half || t->is_bf16) return t->size == 2 ? (A32VfpShape){A32_VFP_HALF, 1, 1, 1} : (A32VfpShape){0};
    if (zero_cc_type_is_complex(t)) {
        if (t->base && !t->base->is_long_double &&
            (t->base->tag == TYPE_FLOAT || t->base->tag == TYPE_DOUBLE)) {
            unsigned w = t->base->tag == TYPE_FLOAT ? 1 : 2;
            return (A32VfpShape){A32_VFP_COMPLEX, 2, w, w};
        }
        return (A32VfpShape){0};
    }
    if (zero_cc_type_is_vector(t)) {
        if (t->size == 8 || t->size == 16)
            return (A32VfpShape){A32_VFP_OBJECT, (unsigned)t->size / 8, 2, (unsigned)t->size / 4};
        return (A32VfpShape){0};
    }
    if (t->tag == TYPE_FLOAT || t->tag == TYPE_DOUBLE) {
        unsigned w = t->tag == TYPE_FLOAT ? 1 : 2;
        return (A32VfpShape){A32_VFP_SCALAR, 1, w, w};
    }
    if (t->tag == TYPE_STRUCT && t->members && !t->is_vla_struct &&
        t->member_count >= 1 && t->member_count <= 4) {
        const ZeroCCStructMember *m = t->members;
        unsigned w = m[0].tag == TYPE_FLOAT ? 1 : m[0].tag == TYPE_DOUBLE ? 2 : 0;
        if (!w || t->align != 4 * w || t->size != 4 * w * t->member_count) return (A32VfpShape){0};
        for (size_t i = 0; i < t->member_count; i++) {
            if (m[i].tag != m[0].tag || m[i].size != 4 * w || m[i].offset != 4 * w * i ||
                m[i].is_complex || m[i].is_long_double || m[i].is_float128 || m[i].is_decimal ||
                m[i].is_bitfield || m[i].sso_be || m[i].anon_depth) return (A32VfpShape){0};
        }
        return (A32VfpShape){A32_VFP_OBJECT, (unsigned)t->member_count, w, w};
    }
    return (A32VfpShape){0};
}

/* Mix only known VFP shapes and ordinary one/two-word integer or pointer
 * args. Variadic and nested functions are checked by the caller of this
 * predicate and do not enter the fixed-signature path. */
static inline bool zc_a32_vfp_supported_param(const ZeroCCType *t, A32VfpShape shape) {
    /* Sprint 742: _Complex _Float16 is a 4-byte core-word competitor
     * (GCC placement); admitting it lets the plain FP neighbours use
     * group S-lane placement on both sides instead of the legacy
     * window, whose callee FP counting disagreed with the caller. */
    if (zero_cc_type_is_complex(t) && t->base && t->base->is_half && t->size == 4)
        return true;
    /* Sprint 744: vector sizes without a VFP object shape (4, 32),
     * _Float128, and __int128 are core/stack competitors like
     * _Complex _Float16: generic placement for the competitor itself,
     * group S-lane placement for plain FP neighbours. The legacy
     * window lost the plain float after such a competitor. */
    if (zero_cc_type_is_vector(t) || t->is_float128 ||
        (zero_cc_type_is_integer(t) && t->size == 16))
        return true;
    return shape.kind != A32_VFP_NONE ||
           (!t->is_half && !t->is_bf16 && !t->is_decimal && !t->is_long_double && !t->is_float128 &&
            (zero_cc_type_is_pointer(t) || (zero_cc_type_is_integer(t) && t->size <= 8)));
}

static inline bool zc_a32_group_signature(const ZeroCCType *params, size_t n) {
    bool has_group = false;
    if (!params) return false;
    for (size_t i = 0; i < n; i++) {
        A32VfpShape shape = zc_a32_vfp_shape(&params[i]);
        if (!zc_a32_vfp_supported_param(&params[i], shape)) return false;
        if (shape.kind > A32_VFP_SCALAR || zero_cc_type_is_complex(&params[i]) ||
            zero_cc_type_is_vector(&params[i]) || params[i].is_float128 ||
            (zero_cc_type_is_integer(&params[i]) && params[i].size == 16)) has_group = true;
    }
    return has_group;
}

static inline int zc_a32_vfp_stack_word(int pos, A32VfpShape shape) {
    return shape.words == 2 ? (pos + 1) & ~1 : pos;
}

static inline int zc_a32_vfp_addr(ZeroCCCompiler *c, int base, unsigned off) {
    if (off == 0) return base;
    int delta = zc_alloc_temp(c), addr = zc_alloc_temp(c);
    ir_emit_mov_imm(c, delta, (int)off);
    ir_emit_add(c, addr, base, delta);
    return addr;
}

static inline void zc_a32_spill_stack_words(ZeroCCCompiler *c, int source, int32_t slot, unsigned words) {
    for (unsigned i = 0; i < words; i++) {
        int tmp = zc_alloc_temp(c);
        ir_emit_load_32(c, tmp, zc_a32_vfp_addr(c, source, 4 * i));
        ir_emit_store(c, tmp, BE(c)->fp_reg, -slot + (int32_t)(4 * i));
    }
}

/* The object's ABI bits live in consecutive local frame words. Each
 * register group is assigned once, before emitting per-register loads. */
static inline int zc_a32_vfp_spill(ZeroCCCompiler *c, A32VfpShape shape, int temp,
                                   const TypeInfo *arg_type, bool word_value) {
    int bytes = (int)(4 * shape.words * shape.units);
    int slot = c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + ((bytes + 7) & ~7);
    if (shape.kind == A32_VFP_OBJECT) {
        if (word_value) ir_emit_store(c, temp, BE(c)->fp_reg, -slot);
        else zc_a32_spill_stack_words(c, temp, slot, shape.words * shape.units);
    } else if (shape.kind == A32_VFP_HALF) {
        ir_emit_store(c, temp, BE(c)->fp_reg, -slot);
    } else if (shape.kind == A32_VFP_SCALAR) {
        if (shape.words == 2) ir_emit_fstore(c, temp, TEMP_NONE, -slot);
        else {
            int addr = zc_alloc_temp(c);
            ir_emit_lea(c, addr, BE(c)->fp_reg, -slot);
            ir_emit_vstoress(c, addr, temp);
        }
    } else {
        const TypeInfo *elem = arg_type && arg_type->kind == TYPE_KIND_COMPLEX
                               ? arg_type->details.array.base : NULL;
        size_t elem_size = elem ? type_size(elem) : 0;
        if (elem && type_is_floating(elem) && elem_size == 4 * shape.words) {
            zc_a32_spill_stack_words(c, temp, slot, shape.words * shape.units);
            return slot;
        }
        for (unsigned i = 0; i < 2; i++) {
            int real = temp;
            if (elem) {
                int addr = zc_a32_vfp_addr(c, temp, i * (unsigned)elem_size);
                real = zc_alloc_temp(c);
                if (type_is_floating(elem) && elem_size == 4) ir_emit_vloadss(c, real, addr);
                else if (type_is_floating(elem)) ir_emit_vloadsd(c, real, addr);
                else {
                    int word = real;
                    if (elem_size == 1) ir_emit_load_byte(c, word, addr);
                    else if (elem_size == 2) ir_emit_load_16(c, word, addr);
                    else if (elem_size == 4) ir_emit_load_32(c, word, addr);
                    else ir_emit_deref(c, word, addr);
                    lower_extend_narrow(c, word, elem);
                    real = zc_emit_int_to_fp(c, word, elem, shape.words == 1);
                }
            } else if (i == 1) {
                real = zc_alloc_temp(c);
                ir_emit_fmov_imm(c, real, (int64_t)zc_rodata_double_offset(c, 0.0));
            } else if (!c->expr.is_float) {
                real = zc_emit_int_to_fp(c, temp, arg_type, shape.words == 1);
            }
            int32_t off = -slot + (int32_t)(i * shape.words * 4);
            if (shape.words == 2) ir_emit_fstore(c, real, TEMP_NONE, off);
            else {
                int addr = zc_alloc_temp(c);
                ir_emit_lea(c, addr, BE(c)->fp_reg, off);
                ir_emit_vstoress(c, addr, real);
            }
        }
    }
    return slot;
}

/* Reuse named half bits rather than widening and narrowing them again. */
static inline int zc_call_half_bits(ZeroCCCompiler *c, int temp, bool a32_group_mode) {
    if (a32_group_mode && c->expr.half_value_temp == temp && c->expr.half_bits_temp != TEMP_NONE)
        return c->expr.half_bits_temp;
    int bits = zc_alloc_temp(c);
    zc_emit_cvtd2h(c, bits, temp);
    return bits;
}

/* A multiword local struct identifier lowers to its first value word,
 * not its address. Take its storage address before evaluating the value
 * when the VFP argument copy needs the entire homogeneous object. */
static inline int zc_a32_group_local_arg_addr(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                               ASTRef ref, const ZeroCCType *param) {
    if (param->tag != TYPE_STRUCT || param->size <= 4 ||
        zc_a32_vfp_shape(param).kind != A32_VFP_OBJECT || c->lowering.inlining.active_depth)
        return TEMP_NONE;
    ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
    while (node && node->tag == NODE_COMMA) node = zero_cc_ast_get(arena, node->right);
    if (!node || node->tag != NODE_IDENT) return TEMP_NONE;
    const ZeroCCSym *sym = zero_cc_find_local(c, node->s.str);
    if (!sym || sym->is_extern || sym->is_promoted || sym->type.tag != TYPE_STRUCT ||
        sym->type.size != param->size) return TEMP_NONE;

    /* Comma operands to the left still run once, before the object copy. */
    for (ZeroCCASTNode *arg = zero_cc_ast_get(arena, ref); arg != node;
         arg = zero_cc_ast_get(arena, arg->right))
        lower_expr(c, arena, arg->left);
    /* The prefix can lower statement-expression locals and grow the table. */
    sym = zero_cc_find_local(c, node->s.str);
    if (node->line > 0) {
        c->lex.current_line = node->line;
        c->lex.current_col = (uint16_t)node->col;
    }
    c->expr.is_float = c->expr.is_128 = c->expr.is_64 = c->expr.cx_valid = 0;
    return zc_sym_addr(c, sym, 0);
}

static inline bool zc_a32_group_call_arg(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref,
        const ZeroCCType *param, int temp, uint32_t *used, int *stack, int *fp_stream,
        int *ni, int32_t *ioff, uint8_t *ipos, int *nf, int32_t *foff, uint8_t *fpos) {
    A32VfpShape shape = zc_a32_vfp_shape(param);
    if (shape.kind == A32_VFP_NONE) return false;
    ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
    const TypeInfo *arg = node ? ast_node_get_typeinfo(c, node) : NULL;
    if (shape.kind == A32_VFP_SCALAR && arg && arg->kind == TYPE_KIND_COMPLEX)
        temp = zc_complex_to_scalar(c, temp, arg, true, false, param->size, false);
    unsigned words = shape.words * shape.units;
    int lane = abi32_a32_take_vfp(used, words, shape.align);
    /* A single-member float struct can lower to its bits in one GPR,
     * or to an address (for example, an indexed lvalue). Neither the
     * declared parameter type nor the VFP placement distinguishes them. */
    bool word_value = shape.kind == A32_VFP_OBJECT && words == 1 &&
                      !ast_expr_is_struct_addr(c, arena, ref);
    int slot = zc_a32_vfp_spill(c, shape, temp, arg, word_value);
    if (lane < 0) {
        *stack = zc_a32_vfp_stack_word(*stack, shape);
        for (unsigned w = 0; w < words && *ni + *nf < IR_CALL_MAX_ARGS; w++) {
            ipos[*ni] = (uint8_t)(*stack)++;
            ioff[(*ni)++] = slot - (int)(4 * w);
        }
    } else {
        for (unsigned u = 0; u < shape.units && *ni + *nf < IR_CALL_MAX_ARGS; u++) {
            int reg = lane + (int)(u * shape.words);
            int kind = shape.words == 1 ? ABI32_A32_FPSLOT_S0 + reg : ABI32_A32_FPSLOT_D0 + reg / 2;
            fpos[*nf] = 255;
            foff[(*nf)++] = (slot - (int)(4 * u * shape.words)) | (kind << 24);
            (*fp_stream)++;
        }
    }
    return true;
}

static inline bool zc_a32_group_save_param(ZeroCCCompiler *c, const ZeroCCSym *sym,
        uint32_t *used, int *stack, int *count, int32_t *src, int32_t *dst, uint8_t *mode) {
    A32VfpShape shape = zc_a32_vfp_shape(&sym->type);
    if (shape.kind == A32_VFP_NONE) return false;
    int lane = abi32_a32_take_vfp(used, shape.units * shape.words, shape.align);
    if (lane < 0) {
        *stack = zc_a32_vfp_stack_word(*stack, shape);
        for (unsigned w = 0; w < shape.units * shape.words; w++, (*stack)++) {
            if (*count >= ZERO_CC_MAX_PARAMS) continue;
            src[*count] = zc_target_caller_arg_offset(c) + 4 * *stack;
            dst[*count] = sym->stack_offset - (int)(4 * w);
            mode[(*count)++] = ZC_FPSTACK_WORD;
        }
    } else {
        for (unsigned u = 0; u < shape.units; u++) {
            int reg = lane + (int)(u * shape.words);
            ir_emit_param_save_fp(c, shape.words == 1 ? reg : reg / 2,
                                 sym->stack_offset - (int)(4 * u * shape.words), shape.words == 1 ? 6 : 0);
        }
    }
    return true;
}


/* Sprint 744: _Float128 group placement, mirrored caller/callee:
 * four S lanes (two D registers), else four stack words. */
static inline bool zc_a32_group_save_f128(ZeroCCCompiler *c, const ZeroCCSym *sym,
        uint32_t *used, int *stack, int *count, int32_t *src, int32_t *dst, uint8_t *mode) {
    int lane = abi32_a32_take_vfp(used, 4, 2);
    if (lane >= 0) {
        ir_emit_param_save_fp(c, lane / 2, sym->stack_offset, 0);
        ir_emit_param_save_fp(c, lane / 2 + 1, sym->stack_offset - 8, 0);
        return true;
    }
    for (int chunk = 0; chunk < 2; chunk++) {
        if (*count < ZERO_CC_MAX_PARAMS) {
            src[*count] = zc_target_caller_arg_offset(c) + 4 * *stack;
            dst[*count] = sym->stack_offset - 8 * chunk;
            mode[(*count)++] = ZC_FPSTACK_WORD;
        }
        *stack += 2;
    }
    return true;
}

static inline void zc_a32_group_call_f128_stack(ZeroCCCompiler *c, int temp,
        int *stack, int *ni, int32_t *ioff, uint8_t *ipos) {
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 16;
    int32_t slot = c->loc.stack_frame;
    ir_emit_fstore(c, (uint32_t)temp, TEMP_NONE, -slot);
    int zero = zc_alloc_temp(c);
    ir_emit_mov_imm(c, zero, 0);
    ir_emit_store(c, (uint32_t)zero, BE(c)->fp_reg, -(slot - 8));
    ir_emit_store(c, (uint32_t)zero, BE(c)->fp_reg, -(slot - 12));
    for (int w = 0; w < 4; w++) {
        ipos[*ni] = (uint8_t)(*stack)++;
        ioff[(*ni)++] = slot - 4 * w;
    }
}

#endif
