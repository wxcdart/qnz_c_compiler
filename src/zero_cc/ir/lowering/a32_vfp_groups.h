/* Fixed AAPCS-VFP argument shapes shared by call and parameter lowering. */
#ifndef ZERO_CC_A32_VFP_GROUPS_H
#define ZERO_CC_A32_VFP_GROUPS_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/abi32.h"
#include "zero_cc/ir/lowering/call_fp_slots.h"
#include "zero_cc/isa/tramp_stub.h" /* A32VfpShape + group signature (750) */

static inline int zc_a32_vfp_stack_word(int pos, A32VfpShape shape) {
    return shape.words == 2 ? abi32_a32_even_word(pos) : pos;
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
        if (word_value && shape.elem_bytes == 2 && shape.units > 1) {
            /* Sprint 1492: a two-half record arrives as its packed word. */
            int packed = c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
            ir_emit_store(c, temp, BE(c)->fp_reg, -packed);
            temp = zc_alloc_temp(c);
            ir_emit_lea(c, temp, BE(c)->fp_reg, -packed);
            word_value = false;
        }
        if (word_value) ir_emit_store(c, temp, BE(c)->fp_reg, -slot);
        else if (shape.elem_bytes == 2) {
            /* Sprint 825: half HFA expands packed halfwords to S lanes. */
            for (unsigned i = 0; i < shape.units; i++) {
                int tmp = zc_alloc_temp(c);
                ir_emit_load_16(c, tmp, zc_a32_vfp_addr(c, temp, 2 * i));
                ir_emit_store(c, tmp, BE(c)->fp_reg, -slot + (int32_t)(4 * i));
            }
        } else zc_a32_spill_stack_words(c, temp, slot, shape.words * shape.units);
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
    if ((param->tag != TYPE_STRUCT && param->tag != TYPE_UNION) || param->size <= 4 ||
        (!zc_a32_base_pcs(c, false) && zc_a32_vfp_shape(param).kind != A32_VFP_OBJECT &&
         !zc_a32_composite_competitor(param)) || c->lowering.inlining.active_depth)
        return TEMP_NONE;
    ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
    while (node && node->tag == NODE_COMMA) node = zero_cc_ast_get(arena, node->right);
    if (!node || node->tag != NODE_IDENT) return TEMP_NONE;
    const ZeroCCSym *sym = zero_cc_find_local(c, node->s.str);
    if (!sym || sym->is_extern || sym->is_promoted || sym->type.tag != param->tag ||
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
        int *ni, int32_t *ioff, uint8_t *ipos, int *nf, int32_t *foff, uint8_t *fpos,
        int *gp_stream) {
    bool soft = zc_a32_base_pcs(c, false);
    bool record = param->tag == TYPE_STRUCT || param->tag == TYPE_UNION ||
                  zero_cc_type_is_vector(param);
    A32VfpShape shape = zc_a32_vfp_shape(param);
    /* Base PCS scalars and one-word records keep the caller's core paths. */
    if (soft && (!record || param->size <= 4)) return false;
    if (soft || shape.kind == A32_VFP_NONE) {
        /* Sprint 825: non-HFA composite by value in core/stack words
         * (split allowed), not the hidden-pointer convention. */
        if (!soft && !zc_a32_composite_competitor(param)) return false;
        unsigned words = (unsigned)((param->size + 3) / 4);
        int slot = c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) +
                                        (int)((param->size + 7) & ~(size_t)7);
        zc_a32_spill_stack_words(c, temp, slot, words);
        Abi32A32Words place = abi32_a32_place_words(
            *gp_stream, *stack, words, zc_a32_dword_aligned(param));
        if (place.dummy_core) {
            int dummy = zc_alloc_temp(c);
            ir_emit_mov_imm(c, dummy, 0);
            int dslot = c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
            ir_emit_store(c, dummy, BE(c)->fp_reg, -dslot);
            if (*ni + *nf < IR_CALL_MAX_ARGS) {
                ipos[*ni] = 255; ioff[(*ni)++] = dslot;
            }
        }
        /* Cursors advance only for emitted words (IR_CALL_MAX_ARGS cap),
         * matching the pre-extraction loop exactly. */
        unsigned emitted = words;
        int room = IR_CALL_MAX_ARGS - (*ni + *nf);
        if (room < 0) room = 0;
        if (emitted > (unsigned)room) emitted = (unsigned)room;
        *gp_stream = place.core_first + (int)emitted;
        *stack = place.stack_first +
                 (emitted > (unsigned)place.core_words
                      ? (int)emitted - place.core_words : 0);
        for (unsigned w = 0; w < emitted; w++) {
            ipos[*ni] = (int)w < place.core_words
                ? 255 : (uint8_t)(place.stack_first + (int)w - place.core_words);
            ioff[(*ni)++] = slot - (int)(4 * w);
        }
        return true;
    }
    ZeroCCASTNode *node = zero_cc_ast_get(arena, ref);
    const TypeInfo *arg = node ? ast_node_get_typeinfo(c, node) : NULL;
    if (shape.kind == A32_VFP_SCALAR && arg && arg->kind == TYPE_KIND_COMPLEX)
        temp = zc_complex_to_scalar(c, temp, arg, true, false, param->size, false);
    unsigned words = shape.words * shape.units;
    int lane = abi32_a32_take_vfp(used, words, shape.align);
    /* A single-member float struct can lower to its bits in one GPR,
     * or to an address (for example, an indexed lvalue). Neither the
     * declared parameter type nor the VFP placement distinguishes them. */
    bool word_value = shape.kind == A32_VFP_OBJECT &&
                      (words == 1 || (shape.elem_bytes == 2 && param->size <= 4)) &&
                      !zc_record_expr_is_addr(c, arena, ref);
    int slot = zc_a32_vfp_spill(c, shape, temp, arg, word_value);
    if (lane < 0) {
        *stack = zc_a32_vfp_stack_word(*stack, shape);
        /* Sprint 825: half HFA stack form is packed object bytes;
         * the expanded spill slot's low words are not that form, so
         * re-spill packed from the source address. */
        unsigned stack_words = words;
        if (shape.kind == A32_VFP_OBJECT && shape.elem_bytes == 2 &&
            !(word_value && words == 1)) {
            stack_words = (shape.units * 2 + 3) / 4;
            slot = c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
            if (word_value) ir_emit_store(c, temp, BE(c)->fp_reg, -slot);
            else zc_a32_spill_stack_words(c, temp, slot, stack_words);
        }
        for (unsigned w = 0; w < stack_words && *ni + *nf < IR_CALL_MAX_ARGS; w++) {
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
    if (shape.kind == A32_VFP_NONE || zc_a32_base_pcs(c, false)) return false;
    int lane = abi32_a32_take_vfp(used, shape.units * shape.words, shape.align);
    if (lane < 0) {
        *stack = zc_a32_vfp_stack_word(*stack, shape);
        /* Sprint 825: half HFA stack form is packed object bytes. */
        unsigned stack_words = shape.elem_bytes == 2
            ? (shape.units * 2 + 3) / 4 : shape.units * shape.words;
        for (unsigned w = 0; w < stack_words; w++, (*stack)++) {
            if (*count >= ZERO_CC_MAX_PARAMS) continue;
            src[*count] = zc_target_caller_arg_offset(c) + 4 * *stack;
            dst[*count] = sym->stack_offset - (int)(4 * w);
            mode[(*count)++] = ZC_FPSTACK_WORD;
        }
    } else if (shape.elem_bytes == 2) {
        /* Sprint 825: pack S-lane half bits into the object layout. */
        int scratch = c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 16;
        for (unsigned u = 0; u < shape.units; u++)
            ir_emit_param_save_fp(c, lane + (int)u, scratch - (int)(4 * u), 6);
        /* Unpack after every argument register is saved: the copy needs
         * scratch registers that can still hold later integer arguments. */
        for (unsigned u = 0; u < shape.units && *count < ZERO_CC_MAX_PARAMS; u++) {
            src[*count] = -(scratch - (int)(4 * u));
            dst[*count] = sym->stack_offset - (int)(2 * u);
            mode[(*count)++] = ZC_FPSTACK_HALF;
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


/* A variadic signature uses the base PCS: records over 8 bytes travel by value,
 * named or not. Caller, callee entry, va_start and va_arg ask here (1435, 1436). */
static inline bool zc_a32_variadic_record(const ZeroCCCompiler *c, const ZeroCCType *t) {
    if (c->tgt.isa != ISA_AARCH32 || !t) return false;
    if (zero_cc_type_is_vector(t)) return t->size >= 8;
    return t->size > 8 && (t->tag == TYPE_STRUCT || t->tag == TYPE_UNION) && t->members && !t->is_vla_struct;
}

/* Sprint 825: callee side of the composite competitor: core/stack
 * words in argument order, split allowed, 8-byte alignment even. */
static inline bool zc_a32_group_save_composite(ZeroCCCompiler *c, const ZeroCCSym *sym,
        int *int_idx, int *stack, bool variadic) {
    bool ok = zc_a32_base_pcs(c, false)
                  ? ((sym->type.tag == TYPE_STRUCT || sym->type.tag == TYPE_UNION) ||
                     zero_cc_type_is_vector(&sym->type)) && sym->type.size > 4
              : variadic ? zc_a32_variadic_record(c, &sym->type)
                         : zc_a32_composite_competitor(&sym->type);
    if (!ok) return false;
    unsigned words = (unsigned)((sym->type.size + 3) / 4);
    Abi32A32Words place = abi32_a32_place_words(
        *int_idx, *stack, words, zc_a32_dword_aligned(&sym->type));
    *int_idx = place.core_first + place.core_words;
    *stack = place.stack_first + (int)words - place.core_words;
    for (unsigned w = 0; w < words; w++) {
        int32_t dst = sym->stack_offset - (int)(4 * w);
        if ((int)w < place.core_words) {
            ir_emit_param_save_int(c, place.core_first + (int)w, dst);
        } else {
            int32_t off = zc_target_caller_arg_offset(c) +
                          4 * (place.stack_first + (int)w - place.core_words);
            ir_emit_load(c, VREG_0, BE(c)->fp_reg, off);
            ir_emit_store(c, VREG_0, BE(c)->fp_reg, -dst);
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

/* Keep ambiguous records and fixed VFP candidates on their old path.
 * This check picks only existing base-PCS two-word consumers. */
static inline const Abi32A32PairRule *zc_a32_unnamed_unit8_rule(ZeroCCCompiler *c,
                                                               const TypeInfo *type) {
    if (c->tgt.isa != ISA_AARCH32 || !type || type_size(type) != 8)
        return NULL;
    if (type_is_vector(type)) return type_align(type) == 8 ? abi32_a32_base_unit8_rule() : NULL;
    if (!type_is_struct_or_union(type) || !type->details.record.tag) return NULL;
    const ZeroCCType *record = zero_cc_find_struct(c, type->details.record.tag);
    return record && record->members && !record->is_vla_struct && zc_a32_dword_aligned(record)
        ? abi32_a32_base_unit8_rule() : NULL;
}

/* va_arg's view of zc_a32_dword_aligned: TypeInfo carries no member list. */
static inline bool zc_a32_dword_aligned_ti(ZeroCCCompiler *c, const TypeInfo *type) {
    if (!type_is_struct_or_union(type) || !type->details.record.tag) return type_align(type) >= 8;
    const ZeroCCType *record = zero_cc_find_struct(c, type->details.record.tag);
    if (!record) return type_align(type) >= 8;
    return c->tgt.isa == ISA_RISCV32 ? zc_rv32_dword_aligned(record) : zc_a32_dword_aligned(record);
}


static inline bool zc_a32_variadic_by_value(ZeroCCCompiler *c, const TypeInfo *type) {
    if (c->tgt.isa != ISA_AARCH32 || !type || type_size(type) <= 8) return false;
    if (type_is_vector(type)) return true;
    if (!type_is_struct_or_union(type) || !type->details.record.tag) return false;
    return zc_a32_variadic_record(c, zero_cc_find_struct(c, type->details.record.tag));
}

/* Sprint 1022: AAPCS32 align-8 composite (e.g. union{long long;
 * struct{int,int}}) starts on an even core register, or an even
 * stack word once core registers are exhausted -- after an sret
 * pointer in r0 its words are r2/r3, not r1/r2. Emit the skipped
 * word as an explicit dummy slot (abi32_a32_place_words rule). */
static inline void zc_a32_align8_composite_pad(ZeroCCCompiler *c, size_t arg_align,
        int gp_regs_avail, int *gp_stream, int *int_arg_idx,
        int32_t *int_spill_offsets, uint8_t *int_spill_stack_pos,
        int *stack_arg_count, const Abi32A32PairRule *rule) {
    if (arg_align < 8) return;
    int core_pad, stack_pad;
    if (rule && gp_regs_avail == 4) {
        int gp = *gp_stream, stack = *stack_arg_count;
        Abi32A32Pair loc = abi32_a32_take_base_pair(rule, &gp, &stack, &core_pad);
        stack_pad = loc.stack > *stack_arg_count;
    } else {
        core_pad = (*gp_stream & 1) && *gp_stream < gp_regs_avail;
        stack_pad = *gp_stream + core_pad >= gp_regs_avail && (*stack_arg_count & 1);
    }
    if (core_pad) {
        int dummy = zc_alloc_temp(c);
        ir_emit_mov_imm(c, dummy, 0);
        lower_call_cx_word_slot(c, dummy, gp_regs_avail, gp_stream, int_arg_idx,
                                int_spill_offsets, int_spill_stack_pos, stack_arg_count);
    }
    if (stack_pad) {
        int dummy = zc_alloc_temp(c);
        ir_emit_mov_imm(c, dummy, 0);
        lower_call_cx_word_slot(c, dummy, gp_regs_avail, gp_stream, int_arg_idx,
                                int_spill_offsets, int_spill_stack_pos, stack_arg_count);
    }
}

/* RV32 ILP32D: 8-byte aligned aggregates/vectors align on the stack when
 * named (no GP register skip), and align in both GP registers and stack
 * when unnamed variadic. */
static inline void zc_rv32_align8_composite_pad(ZeroCCCompiler *c,
        bool is_struct_u, bool is_vec8, bool unnamed,
        const ZeroCCType *pad_type, const TypeInfo *pad_ti,
        int gp_regs_avail, int *gp_stream, int *int_arg_idx,
        int32_t *int_spill_offsets, uint8_t *int_spill_stack_pos,
        int *stack_arg_count) {
    if (c->tgt.isa != ISA_RISCV32 || (!is_struct_u && !is_vec8)) return;
    bool pad_dword = is_vec8 || (pad_type ? zc_rv32_dword_aligned(pad_type)
                                          : pad_ti && zc_a32_dword_aligned_ti(c, pad_ti));
    if (!pad_dword) return;
    if (unnamed) {
        zc_a32_align8_composite_pad(c, 8, gp_regs_avail, gp_stream, int_arg_idx,
                                    int_spill_offsets, int_spill_stack_pos,
                                    stack_arg_count, NULL);
    } else if (*gp_stream >= gp_regs_avail && (*stack_arg_count & 1)) {
        int dummy = zc_alloc_temp(c);
        ir_emit_mov_imm(c, dummy, 0);
        lower_call_cx_word_slot(c, dummy, gp_regs_avail, gp_stream, int_arg_idx,
                                int_spill_offsets, int_spill_stack_pos, stack_arg_count);
    }
}

/* Sprint 472: place an 8-byte spill slot as an even-aligned GP register pair (or 8-byte-aligned stack
 * slot) - the AAPCS32/ILP32 convention for a variadic 8-byte argument on a 32-bit target. Mirrors the
 * scalar double var-arg path below. */
static inline void zc_ilp32_va_pair_place(ZeroCCCompiler *c, int32_t slot, int gp_regs_avail, int *gp_stream, int *int_arg_idx, int32_t *int_spill_offsets, uint8_t *int_spill_stack_pos, int *stack_arg_count) {
    if ((*gp_stream) < gp_regs_avail && ((*gp_stream) & 1)) {
        int dummy = zc_alloc_temp(c);
        ir_emit_mov_imm(c, dummy, 0);
        int_spill_stack_pos[(*int_arg_idx)] = 255;
        (*gp_stream)++;
        c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
        c->loc.stack_frame += 8;
        int_spill_offsets[(*int_arg_idx)] = c->loc.stack_frame;
        ir_emit_store(c, dummy, BE(c)->fp_reg, -int_spill_offsets[(*int_arg_idx)]);
        (*int_arg_idx)++;
    }
    if ((*gp_stream) + 1 < gp_regs_avail) {
        int_spill_stack_pos[(*int_arg_idx)] = 255;
        int_spill_offsets[(*int_arg_idx)] = slot;
        (*gp_stream)++;
        (*int_arg_idx)++;
        int_spill_stack_pos[(*int_arg_idx)] = 255;
        int_spill_offsets[(*int_arg_idx)] = slot - 4;
        (*gp_stream)++;
        (*int_arg_idx)++;
    } else {
        (*gp_stream) = gp_regs_avail;
        if ((*stack_arg_count) & 1) (*stack_arg_count)++;
        int_spill_stack_pos[(*int_arg_idx)] = (uint8_t)((*stack_arg_count)++);
        int_spill_offsets[(*int_arg_idx)] = slot;
        (*int_arg_idx)++;
        int_spill_stack_pos[(*int_arg_idx)] = (uint8_t)((*stack_arg_count)++);
        int_spill_offsets[(*int_arg_idx)] = slot - 4;
        (*int_arg_idx)++;
    }
}


/* A callee declared with () names no parameter types. A record argument must
 * still be placed as the prototyped definition expects (float records in VFP
 * registers, 8-byte records on even words), so describe the call by its
 * promoted argument types. Returns 0, leaving the core-word path, when there
 * is no record or an argument cannot be described. */
static inline int zc_a32_unproto_params(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef arg,
                                        ZeroCCType *out, int max) {
    if (c->tgt.isa != ISA_AARCH32) return 0;
    int n = 0;
    bool has_record = false;
    for (; arg != AST_NULL; arg = zero_cc_ast_get(arena, arg)->next) {
        const TypeInfo *ti = ast_node_get_typeinfo(c, zero_cc_ast_get(arena, arg));
        if (!ti || n >= max) return 0;
        if (ti->kind == TYPE_KIND_STRUCT || ti->kind == TYPE_KIND_UNION) {
            const ZeroCCType *record = zero_cc_find_struct(c, ti->details.record.tag);
            if (!record) return 0;
            out[n] = *record;
            has_record = true;
        } else if (ti->kind == TYPE_KIND_ARRAY || ti->kind == TYPE_KIND_POINTER ||
                   ti->kind == TYPE_KIND_FUNCTION) {
            out[n] = zero_cc_type_uint32(); /* one core word */
        } else if (ti->kind == TYPE_KIND_FLOAT || ti->kind == TYPE_KIND_DOUBLE) {
            if (ti->dec_width || ti->is_float128) return 0;
            out[n] = zero_cc_type_double();
        } else if (ti->kind == TYPE_KIND_BOOL || ti->kind == TYPE_KIND_CHAR ||
                   ti->kind == TYPE_KIND_ENUM || (ti->kind == TYPE_KIND_SHORT &&
                   !ti->is_half && !ti->is_bf16)) {
            out[n] = zero_cc_type_int();
        } else if (ti->kind == TYPE_KIND_INT || ti->kind == TYPE_KIND_LONG) {
            out[n] = typeinfo_to_zero_cc_type(ti);
        } else {
            return 0;
        }
        n++;
    }
    return has_record ? n : 0;
}

#endif
