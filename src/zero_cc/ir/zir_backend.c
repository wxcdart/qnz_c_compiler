#include "zero_cc/ir/zir_backend.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/isa/x86/x86_win64_seh.h"
#include "zero_cc/ir/lowering/call_fp_slots.h"
#include "zero_cc/types/symbol_mgmt.h"
#include "zero_cc/ir/zir_load.h"

/* Backend entry (M1 slice 4): see zir_backend.h.  The translation
 * mirrors the scalar shapes C lowering emits, because the optimizer,
 * register allocator, and both emitters key on those shapes:
 *
 *   - parameters are saved into frame slots at entry
 *     (PARAM_SAVE_INT/FP for register arguments, a caller-stack copy
 *     for stack arguments) and each parameter temp is defined once
 *     by a load from its slot, so body temps are ordinary temps;
 *   - a call spills every argument to a fresh frame slot, reloads
 *     integer arguments then FP arguments into fresh temps, and
 *     packs them int-stream-first into OP_CALL + OP_CALL_ARG +
 *     OP_CALL_FPSLOT, with caller-stack positions assigned in
 *     signature order across both streams;
 *   - RET stages to VREG_0 / VREG_F0 and jumps to a synthesized
 *     epilogue label at the end of the stream.
 *
 * Producer integer stores are address-first (registry order); the
 * internal STORE_* stream is value-first, so translation swaps the
 * two temps.  FP stores already agree (address, value).
 * Symbol operands translate to the internal forms: LEA_RIP @name is
 * the address of the named symbol (OP_MOV_GLOBAL, whose internal
 * meaning is address-of), MOV_GLOBAL @g is the 64-bit load at @g
 * (address temp + OP_DEREF), and FMOV_IMM's exact bit pattern is
 * interned in .rodata (the internal imm64 is a rodata offset).
 */

typedef struct {
    ZeroCCCompiler *c;
    const ZcZirModule *module;
    char *err;
    size_t err_cap;
    size_t *fn_idx;      /* per decl: function-table index or (size_t)-1 */
    size_t *rodata_off;  /* per decl: .rodata offset for rodata decls */
} ZirBackend;

static bool zir_fail(ZirBackend *b, const char *msg) {
    if (b->err && b->err_cap > 0) {
        snprintf(b->err, b->err_cap, "zir: %s", msg);
    }
    return false;
}

static bool zir_fail_name(ZirBackend *b, const char *what, const char *name) {
    if (b->err && b->err_cap > 0) {
        snprintf(b->err, b->err_cap, "zir: %s '@%s'", what, name ? name : "?");
    }
    return false;
}

static bool zir_is_fp(ZcZirType t) {
    return t == ZC_ZIR_F32 || t == ZC_ZIR_F64;
}

static bool zir_type_valid(ZcZirType t) {
    return t >= ZC_ZIR_VOID && t <= ZC_ZIR_PTR;
}

/* Narrow integer values are canonical in temps: sign-extended from
 * their declared width at every signature boundary (parameter
 * definition, call argument/result, RET), mirroring f32 rounding.
 * Without this a caller that only sets the low byte/word would leak
 * garbage upper bits into the callee temp. */
static void zir_canonical_int(ZeroCCCompiler *c, uint32_t temp, ZcZirType t) {
    if (t == ZC_ZIR_I8) ir_emit_sext(c, (int)temp, 1);
    else if (t == ZC_ZIR_I16) ir_emit_sext(c, (int)temp, 2);
    else if (t == ZC_ZIR_I32) ir_emit_sext(c, (int)temp, 4);
}

static bool zir_memory_op(uint16_t op) {
    switch (op) {
        case OP_DEREF: case OP_LOAD_BYTE: case OP_LOAD_16: case OP_LOAD_32:
        case OP_STORE_BYTE: case OP_STORE_16: case OP_STORE_32:
        case OP_STORE_64: case OP_VLOADSS: case OP_VLOADSD:
        case OP_VSTORESS: case OP_VSTORESD:
            return true;
        default:
            return false;
    }
}

static size_t zir_type_size(ZcZirType t) {
    switch (t) {
    case ZC_ZIR_I8: return 1;
    case ZC_ZIR_I16: return 2;
    case ZC_ZIR_I32: case ZC_ZIR_F32: return 4;
    case ZC_ZIR_I64: case ZC_ZIR_F64: case ZC_ZIR_PTR: return 8;
    default: return 0;
    }
}

static ZeroCCType zir_cc_type(ZcZirType t) {
    switch (t) {
    case ZC_ZIR_I8: return zero_cc_type_schar();
    case ZC_ZIR_I16: return zero_cc_type_int16();
    case ZC_ZIR_I32: return zero_cc_type_int();
    case ZC_ZIR_I64: return zero_cc_type_int64();
    case ZC_ZIR_F32: return zero_cc_type_float();
    case ZC_ZIR_F64: return zero_cc_type_double();
    case ZC_ZIR_PTR: {
        ZeroCCType v = zero_cc_type_void();
        return zero_cc_type_ptr(&v);
    }
    default: return zero_cc_type_void();
    }
}

static const ZcZirDecl *zir_find_decl(ZirBackend *b, const char *name,
                                      size_t *idx_out) {
    for (size_t i = 0; i < b->module->decl_count; i++) {
        if (strcmp(b->module->decls[i].name, name) == 0) {
            if (idx_out) *idx_out = i;
            return &b->module->decls[i];
        }
    }
    return NULL;
}

static bool zir_align_ok(uint32_t align) {
    return align == 0 || (align <= 4096 && (align & (align - 1)) == 0);
}

static size_t zir_pad_section(ZeroCCBuffer *buf, size_t align) {
    while (align > 1 && (buf->length % align) != 0) {
        zero_cc_emit_u8(buf, 0);
    }
    return buf->length;
}

/* Register globals, rodata, externs, and function signatures so
 * every symbol a body references resolves before any body emits. */
static bool zir_register_decls(ZirBackend *b) {
    ZeroCCCompiler *c = b->c;
    for (size_t i = 0; i < b->module->decl_count; i++) {
        const ZcZirDecl *d = &b->module->decls[i];
        if (!d->name || strlen(d->name) >= 128) {
            return zir_fail(b, "symbol name missing or too long");
        }
        if (!zir_align_ok(d->align)) {
            return zir_fail_name(b, "alignment is not a power of two for", d->name);
        }
        if (d->kind == ZC_ZIR_DECL_GLOBAL) {
            size_t size = zir_type_size(d->type);
            if (size == 0) return zir_fail_name(b, "global has void type", d->name);
            if (d->align != 0 && d->align < size) {
                return zir_fail_name(b, "global alignment below type size for", d->name);
            }
            if (d->type == ZC_ZIR_PTR && d->has_init && d->init_i64 != 0) {
                return zir_fail_name(b, "ptr global initializer must be 0 for", d->name);
            }
            ZeroCCType type = zir_cc_type(d->type);
            size_t align = d->align ? d->align : size;
            if (align > type.align) type.align = align;
            size_t off = zir_pad_section(&c->out.data_section, align);
            uint64_t bits = zir_is_fp(d->type) ? d->init_f64_bits
                                               : (uint64_t)d->init_i64;
            if (!d->has_init) bits = 0;
            for (size_t k = 0; k < size; k++) {
                zero_cc_emit_u8(&c->out.data_section,
                                   (uint8_t)(bits >> (8 * k)));
            }
            if (d->is_private && d->binding == ZC_ZIR_BIND_WEAK) {
                return zir_fail_name(b, "global cannot be both private and weak", d->name);
            }
            ZcZirBinding bind = zc_zir_decl_binding(d);
            if (bind == ZC_ZIR_BIND_PRIVATE && d->visibility != ZC_ZIR_VIS_DEFAULT) {
                return zir_fail_name(b, "private global cannot have non-default visibility", d->name);
            }
            uint8_t sym_vis = d->visibility == ZC_ZIR_VIS_HIDDEN ? ZC_SYM_VIS_HIDDEN
                            : d->visibility == ZC_ZIR_VIS_PROTECTED ? ZC_SYM_VIS_PROTECTED
                            : ZC_SYM_VIS_DEFAULT;
            if (add_global_var(c, d->name, type, off, size,
                               bind == ZC_ZIR_BIND_PRIVATE, d->has_init) < 0) {
                return zir_fail(b, "out of memory registering global");
            }
            ZeroCCGlobalVar *gv = find_global_var(c, d->name);
            if (gv) {
                gv->is_weak = (bind == ZC_ZIR_BIND_WEAK) ? 1 : 0;
                gv->visibility = sym_vis;
            }
        } else if (d->kind == ZC_ZIR_DECL_RODATA) {
            if (d->is_private && d->binding == ZC_ZIR_BIND_WEAK) {
                return zir_fail_name(b, "rodata cannot be both private and weak", d->name);
            }
            ZcZirBinding bind = zc_zir_decl_binding(d);
            if (bind == ZC_ZIR_BIND_PRIVATE && d->visibility != ZC_ZIR_VIS_DEFAULT) {
                return zir_fail_name(b, "private rodata cannot have non-default visibility", d->name);
            }
            uint8_t sym_vis = d->visibility == ZC_ZIR_VIS_HIDDEN ? ZC_SYM_VIS_HIDDEN
                            : d->visibility == ZC_ZIR_VIS_PROTECTED ? ZC_SYM_VIS_PROTECTED
                            : ZC_SYM_VIS_DEFAULT;
            size_t align = d->align ? d->align : 1;
            size_t off = zir_pad_section(&c->out.rodata_section, align);
            zero_cc_buf_put_bytes(&c->out.rodata_section, d->bytes,
                                  d->byte_count);
            b->rodata_off[i] = off;
            ZeroCCType type = zero_cc_type_schar();
            type.tag = TYPE_ARRAY;
            type.size = d->byte_count;
            type.align = align;
            type.is_const = true;
            if (add_global_var(c, d->name, type, off, d->byte_count,
                               bind == ZC_ZIR_BIND_PRIVATE, true) < 0) {
                return zir_fail(b, "out of memory registering rodata");
            }
            ZeroCCGlobalVar *gv = find_global_var(c, d->name);
            if (gv) {
                gv->is_rodata = true;
                gv->is_weak = (bind == ZC_ZIR_BIND_WEAK) ? 1 : 0;
                gv->visibility = sym_vis;
            }
        } else {
            if (!zir_type_valid(d->type)) {
                return zir_fail_name(b, "function has invalid return type", d->name);
            }
            if (d->is_private && d->binding == ZC_ZIR_BIND_WEAK) {
                return zir_fail_name(b, "function cannot be both private and weak", d->name);
            }
            ZcZirBinding bind = zc_zir_decl_binding(d);
            if (d->kind == ZC_ZIR_DECL_EXTERN && bind == ZC_ZIR_BIND_PRIVATE) {
                return zir_fail_name(b, "extern cannot be private", d->name);
            }
            if (bind == ZC_ZIR_BIND_PRIVATE && d->visibility != ZC_ZIR_VIS_DEFAULT) {
                return zir_fail_name(b, "private function cannot have non-default visibility", d->name);
            }
            uint8_t sym_vis = d->visibility == ZC_ZIR_VIS_HIDDEN ? ZC_SYM_VIS_HIDDEN
                            : d->visibility == ZC_ZIR_VIS_PROTECTED ? ZC_SYM_VIS_PROTECTED
                            : ZC_SYM_VIS_DEFAULT;
            for (size_t pp = 0; pp < d->param_count; pp++) {
                if (!zir_type_valid(d->params[pp].type) ||
                    d->params[pp].type == ZC_ZIR_VOID) {
                    return zir_fail_name(b, "parameter has invalid type on", d->name);
                }
                if (d->kind == ZC_ZIR_DECL_FUNC &&
                    (!d->params[pp].name ||
                     strlen(d->params[pp].name) >= 128)) {
                    return zir_fail_name(b, "parameter name missing or too long on", d->name);
                }
            }
            if (c->syms.function_count >= ZERO_CC_MAX_FUNCTIONS) {
                return zir_fail(b, "too many functions");
            }
            if (d->param_count > ZERO_CC_MAX_PARAMS) {
                return zir_fail_name(b, "too many parameters on", d->name);
            }
            size_t fi = c->syms.function_count++;
            ZeroCCFunction *fn = &c->syms.functions[fi];
            memset(fn, 0, sizeof(*fn));
            fn->owner_tu = c->tu_index;
            fn->nested_enclosing_fn_idx = (size_t)-1;
            fn->tramp_stub_fn_idx = -1;
            snprintf(fn->name, sizeof(fn->name), "%s", d->name);
            fn->return_type = zir_cc_type(d->type);
            fn->ret_struct_sz = fn->return_type.size;
            fn->param_count = d->param_count;
            fn->has_prototype = true;
            fn->is_static = (bind == ZC_ZIR_BIND_PRIVATE);
            fn->is_weak = (bind == ZC_ZIR_BIND_WEAK) ? 1 : 0;
            fn->visibility = sym_vis;
            if (d->kind == ZC_ZIR_DECL_EXTERN) {
                fn->is_prototype = true;
                fn->is_external = true;
            }
            if (d->param_count > 0) {
                Arena *farena = zero_cc_get_fn_arena(c);
                fn->param_names = (const char **)arena_alloc(
                    farena, d->param_count * sizeof(const char *));
                fn->param_types = (ZeroCCType *)arena_alloc(
                    farena, d->param_count * sizeof(ZeroCCType));
                if (!fn->param_names || !fn->param_types) {
                    return zir_fail(b, "out of memory registering function");
                }
                for (size_t p = 0; p < d->param_count; p++) {
                    fn->param_names[p] = d->params[p].name;
                    fn->param_types[p] = zir_cc_type(d->params[p].type);
                }
            }
            b->fn_idx[i] = fi;
        }
    }
    return true;
}

/* Intern an exact binary64 pattern in .rodata for OP_FMOV_IMM. */
static int64_t zir_intern_f64(ZirBackend *b, uint64_t bits) {
    ZeroCCBuffer *ro = &b->c->out.rodata_section;
    size_t off = zir_pad_section(ro, 8);
    for (int k = 0; k < 8; k++) {
        zero_cc_emit_u8(ro, (uint8_t)(bits >> (8 * k)));
    }
    return (int64_t)off;
}

typedef struct {
    ZirBackend *b;
    const ZcZirDecl *decl;
    int32_t *param_slots;
    uint32_t epilogue_label;
    uint32_t next_label;
} ZirFunc;

/* Allocate a fresh frame slot (8 bytes, 8-aligned) and return its
 * positive frame offset, growing c->loc.stack_frame.  Callers emit
 * the slot's uses after allocating, exactly as C call lowering does;
 * the backend tail computes the final frame from stack_frame. */
static int32_t zir_frame_slot(ZirFunc *f) {
    ZeroCCCompiler *c = f->b->c;
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    return c->loc.stack_frame;
}

/* Save incoming parameters into frame slots and define each
 * parameter temp from its slot.  Register arguments use
 * PARAM_SAVE_INT/FP; stack arguments are copied from the caller
 * stack after every register save, so the copy temps cannot clobber
 * a not-yet-saved argument register.  On RISC-V64 a named FP
 * argument past the fa window rides the integer stream (LP64D),
 * mirroring C lowering. */
static bool zir_emit_params(ZirFunc *f) {
    ZirBackend *b = f->b;
    ZeroCCCompiler *c = b->c;
    const ZcZirDecl *d = f->decl;
    int int_cap = BE(c)->conv->int_arg_reg_count;
    int fp_cap = BE(c)->conv->fp_arg_reg_count;
    int int_idx = 0, fp_idx = 0, stack_idx = 0;
    /* Deferred caller-stack copies: slot + stack position + class. */
    int32_t *copy_slot = NULL;
    int *copy_pos = NULL;
    bool *copy_fp = NULL;
    bool *copy_single = NULL;
    size_t copy_count = 0;
    if (d->param_count > 0) {
        copy_slot = malloc(d->param_count * sizeof(int32_t));
        copy_pos = malloc(d->param_count * sizeof(int));
        copy_fp = malloc(d->param_count * sizeof(bool));
        copy_single = malloc(d->param_count * sizeof(bool));
        if (!copy_slot || !copy_pos || !copy_fp || !copy_single) {
            free(copy_slot); free(copy_pos); free(copy_fp); free(copy_single);
            return zir_fail(b, "out of memory in parameter synthesis");
        }
    }
    for (size_t p = 0; p < d->param_count; p++) {
        int32_t slot = f->param_slots[p];
        bool is_fp = zir_is_fp(d->params[p].type);
        bool single = d->params[p].type == ZC_ZIR_F32;
        if (is_fp && fp_idx < fp_cap) {
            ir_emit_param_save_fp(c, fp_idx, slot, single ? 1 : 0);
            fp_idx++;
        } else if (is_fp && c->tgt.isa == ISA_RISCV64 && int_idx < int_cap) {
            ir_emit_param_save_int(c, int_idx, slot);
            int_idx++;
            fp_idx++;
        } else if (!is_fp && int_idx < int_cap) {
            ir_emit_param_save_int(c, int_idx, slot);
            int_idx++;
        } else {
            copy_slot[copy_count] = slot;
            copy_pos[copy_count] = stack_idx++;
            copy_fp[copy_count] = is_fp;
            copy_single[copy_count] = single;
            copy_count++;
            if (is_fp) fp_idx++; else int_idx++;
        }
    }
    c->lowering.incoming_stack_args = stack_idx > 0;
    for (size_t k = 0; k < copy_count; k++) {
        int32_t src = zc_target_caller_arg_offset(c) + 8 * copy_pos[k];
        if (copy_fp[k] && copy_single[k]) {
            int addr = zc_alloc_temp(c);
            ir_emit_lea(c, addr, BE(c)->fp_reg, src);
            int value = zc_alloc_temp(c);
            ir_emit_vloadss(c, (uint32_t)value, (uint32_t)addr);
            int dst = zc_alloc_temp(c);
            ir_emit_lea(c, dst, BE(c)->fp_reg, -copy_slot[k]);
            ir_emit_vstoress(c, (uint32_t)dst, (uint32_t)value);
        } else if (copy_fp[k]) {
            int addr = zc_alloc_temp(c);
            ir_emit_lea(c, addr, BE(c)->fp_reg, src);
            int value = zc_alloc_temp(c);
            ir_emit_vloadsd(c, (uint32_t)value, (uint32_t)addr);
            ir_emit_fstore(c, (uint32_t)value, TEMP_NONE, -copy_slot[k]);
        } else {
            int value = zc_alloc_temp(c);
            ir_emit_load(c, value, BE(c)->fp_reg, src);
            ir_emit_store(c, value, BE(c)->fp_reg, -copy_slot[k]);
        }
    }
    free(copy_slot); free(copy_pos); free(copy_fp); free(copy_single);
    for (size_t p = 0; p < d->param_count; p++) {
        uint32_t temp = d->params[p].temp;
        if (d->params[p].type == ZC_ZIR_F32) {
            /* The slot holds single bits in its low word; a 64-bit
             * FLOAD would import stale upper bits (on RISC-V64 that
             * breaks NaN-boxing and CVTSS2SD yields a canonical NaN). */
            int addr = zc_alloc_temp(c);
            ir_emit_lea(c, addr, BE(c)->fp_reg, -f->param_slots[p]);
            ir_emit_vloadss(c, temp, (uint32_t)addr);
        } else if (zir_is_fp(d->params[p].type)) {
            ir_emit_fload(c, temp, TEMP_NONE, -f->param_slots[p]);
        } else {
            ir_emit_load(c, (int)temp, BE(c)->fp_reg, -f->param_slots[p]);
            zir_canonical_int(c, temp, d->params[p].type);
        }
    }
    return true;
}

/* Translate one producer CALL: spill arguments, reload int stream
 * then FP stream, pack OP_CALL + OP_CALL_ARG + OP_CALL_FPSLOT, and
 * capture the result from VREG_0 / VREG_F0.  Argument temps come
 * from the hosted model: src1/src2 hold arguments 0/1 and the
 * OP_CALL_ARG stream after the CALL holds arguments 2+. */
static bool zir_emit_call(ZirFunc *f, const Instr *in, size_t *consumed) {
    ZirBackend *b = f->b;
    ZeroCCCompiler *c = b->c;
    const char *name = (const char *)(intptr_t)in->imm64;
    const ZcZirDecl *callee = name ? zir_find_decl(b, name, NULL) : NULL;
    if (!callee || (callee->kind != ZC_ZIR_DECL_EXTERN &&
                    callee->kind != ZC_ZIR_DECL_FUNC)) {
        return zir_fail_name(b, "call target is not a declared function", name);
    }
    size_t argc = callee->param_count;
    if (argc > IR_CALL_MAX_ARGS) {
        return zir_fail_name(b, "too many call arguments to", name);
    }
    *consumed = argc > 2 ? argc - 2 : 0;
    uint32_t *arg_temps = NULL;
    int32_t *int_slots = NULL, *fp_slots = NULL;
    bool *fp_single = NULL;
    uint8_t *int_pos = NULL, *fp_pos = NULL;
    bool ok = false;
    if (argc > 0) {
        arg_temps = malloc(argc * sizeof(uint32_t));
        int_slots = malloc(argc * sizeof(int32_t));
        fp_slots = malloc(argc * sizeof(int32_t));
        int_pos = malloc(argc * sizeof(uint8_t));
        fp_pos = malloc(argc * sizeof(uint8_t));
        fp_single = malloc(argc * sizeof(bool));
        if (!arg_temps || !int_slots || !fp_slots || !int_pos || !fp_pos || !fp_single) {
            zir_fail(b, "out of memory in call synthesis");
            goto done;
        }
    }
    for (size_t a = 0; a < argc; a++) {
        if (a == 0) arg_temps[a] = in->temp_src1;
        else if (a == 1) arg_temps[a] = in->temp_src2;
        else {
            const Instr *arg = &f->decl->body[(size_t)(in - f->decl->body) + a - 1];
            if (arg->op != OP_CALL_ARG) {
                zir_fail_name(b, "call argument stream is malformed for", name);
                goto done;
            }
            arg_temps[a] = arg->temp_src1;
        }
    }
    {
        int int_cap = BE(c)->conv->int_arg_reg_count;
        int fp_cap = BE(c)->conv->fp_arg_reg_count;
        int int_stream = 0, fp_stream = 0, stack_count = 0;
        int int_count = 0, fp_count = 0;
        for (size_t a = 0; a < argc; a++) {
            bool is_fp = zir_is_fp(callee->params[a].type);
            bool single = callee->params[a].type == ZC_ZIR_F32;
            if (is_fp && c->tgt.isa == ISA_RISCV64 && fp_stream >= fp_cap) {
                /* LP64D named-FP overflow rides the integer stream. */
                int32_t slot = zir_frame_slot(f);
                if (single) {
                    int zero = zc_alloc_temp(c), addr = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, zero, 0);
                    ir_emit_store(c, zero, BE(c)->fp_reg, -slot);
                    ir_emit_lea(c, addr, BE(c)->fp_reg, -slot);
                    ir_emit_vstoress(c, (uint32_t)addr, arg_temps[a]);
                } else {
                    ir_emit_fstore(c, arg_temps[a], TEMP_NONE, -slot);
                }
                int_pos[int_count] = int_stream < int_cap
                    ? 255 : (uint8_t)stack_count++;
                int_slots[int_count++] = slot;
                int_stream++;
                fp_stream++;
            } else if (is_fp) {
                int32_t slot = zir_frame_slot(f);
                if (single) {
                    int addr = zc_alloc_temp(c);
                    ir_emit_lea(c, addr, BE(c)->fp_reg, -slot);
                    ir_emit_vstoress(c, (uint32_t)addr, arg_temps[a]);
                } else {
                    ir_emit_fstore(c, arg_temps[a], TEMP_NONE, -slot);
                }
                fp_pos[fp_count] = fp_stream < fp_cap
                    ? 255 : (uint8_t)stack_count++;
                fp_single[fp_count] = single;
                fp_slots[fp_count++] = slot;
                fp_stream++;
            } else {
                int32_t slot = zir_frame_slot(f);
                uint32_t value = arg_temps[a];
                if (callee->params[a].type == ZC_ZIR_I8 ||
                    callee->params[a].type == ZC_ZIR_I16 ||
                    callee->params[a].type == ZC_ZIR_I32) {
                    value = (uint32_t)zc_alloc_temp(c);
                    ir_emit_mov_reg(c, (int)value, (int)arg_temps[a]);
                    zir_canonical_int(c, value, callee->params[a].type);
                }
                ir_emit_store(c, (int)value, BE(c)->fp_reg, -slot);
                int_pos[int_count] = int_stream < int_cap
                    ? 255 : (uint8_t)stack_count++;
                int_slots[int_count++] = slot;
                int_stream++;
            }
        }
        int total = int_count + fp_count;
        int *all_temps = NULL;
        uint8_t *all_fp = NULL, *all_pos = NULL;
        if (total > 0) {
            all_temps = malloc((size_t)total * sizeof(int));
            all_fp = malloc((size_t)total * sizeof(uint8_t));
            all_pos = malloc((size_t)total * sizeof(uint8_t));
            if (!all_temps || !all_fp || !all_pos) {
                free(all_temps); free(all_fp); free(all_pos);
                zir_fail(b, "out of memory in call synthesis");
                goto done;
            }
        }
        int n = 0;
        for (int a = 0; a < int_count; a++, n++) {
            int reload = zc_alloc_temp(c);
            ir_emit_load(c, reload, BE(c)->fp_reg, -int_slots[a]);
            all_temps[n] = reload;
            all_fp[n] = 0;
            all_pos[n] = int_pos[a];
        }
        for (int a = 0; a < fp_count; a++, n++) {
            int reload = zc_alloc_temp(c);
            ir_emit_fload(c, reload, TEMP_NONE, -fp_slots[a]);
            all_temps[n] = reload;
            all_fp[n] = 1;
            all_pos[n] = fp_pos[a];
        }
        ir_emit_call(c, name);
        Instr *call = (Instr *)&ir_get_buffer(c)[ir_get_count(c) - 1];
        call->temp_dest = (uint32_t)total;
        if (total > 0) call->temp_src1 = (uint32_t)all_temps[0];
        if (total > 1) call->temp_src2 = (uint32_t)all_temps[1];
        call->cond = total > 0 ? all_fp[0] : 0;
        call->width = total > 1 ? all_fp[1] : 0;
        call->imm = (int32_t)(total > 0 ? all_pos[0] : 0) |
                    (int32_t)(total > 1 ? all_pos[1] << 8 : 0);
        call->call_fp_regs = (uint8_t)(fp_count < fp_cap ? fp_count : fp_cap);
        call->line = in->line;
        call->col = in->col;
        for (int a = 2; a < total; a++) {
            ir_emit_call_arg(c, (uint32_t)all_temps[a], all_fp[a], all_pos[a]);
        }
        for (int a = 0; a < fp_count; a++) {
            /* RISC-V reloads float args with flw (NaN-boxed) via the
             * width tag, mirroring zc_call_spill_fp. */
            uint8_t kind = c->tgt.isa == ISA_RISCV64
                ? (fp_single[a] ? ZC_FPSLOT_F32 : ZC_FPSLOT_F64) : 0;
            ir_emit_call_fpslot(c, kind, fp_slots[a]);
        }
        free(all_temps); free(all_fp); free(all_pos);
    }
    if (in->temp_dest != TEMP_NONE) {
        if (zir_is_fp(callee->type)) {
            if (callee->type == ZC_ZIR_F32) {
                /* Widen the single result into the double model. */
                ir_emit_cvtss2sd(c, in->temp_dest, (uint32_t)VREG_F0);
            } else {
                ir_emit_fmov(c, in->temp_dest, (uint32_t)VREG_F0);
            }
        } else {
            ir_emit_mov_reg(c, (int)in->temp_dest, VREG_0);
            zir_canonical_int(c, in->temp_dest, callee->type);
        }
    }
    ok = true;
done:
    free(arg_temps); free(int_slots); free(fp_slots);
    free(int_pos); free(fp_pos); free(fp_single);
    return ok;
}

static bool zir_emit_body(ZirFunc *f) {
    ZirBackend *b = f->b;
    ZeroCCCompiler *c = b->c;
    const ZcZirDecl *d = f->decl;
    for (size_t i = 0; i < d->body_count; i++) {
        const Instr *in = &d->body[i];
        Instr out = *in;
        /* alias_group is a restrict assertion only on memory ops;
         * on OP_CALL the same byte encodes internal call flags, so a
         * producer !noalias must never reach the synthesized stream
         * anywhere else. */
        if (!zir_memory_op(in->op)) out.alias_group = 0;
        switch (in->op) {
        case OP_CALL: {
            size_t consumed = 0;
            if (!zir_emit_call(f, in, &consumed)) return false;
            i += consumed;
            break;
        }
        case OP_CALL_ARG:
            return zir_fail(b, "call argument outside a call stream");
        case OP_RET:
            if (in->temp_src1 != TEMP_NONE) {
                if (zir_is_fp(d->type)) {
                    if (d->type == ZC_ZIR_F32) {
                        ir_emit_cvtsd2ss(c, (uint32_t)VREG_F0, in->temp_src1);
                    } else {
                        ir_emit_fmov(c, (uint32_t)VREG_F0, in->temp_src1);
                    }
                } else if (d->type == ZC_ZIR_I8 || d->type == ZC_ZIR_I16 ||
                           d->type == ZC_ZIR_I32) {
                    int value = zc_alloc_temp(c);
                    ir_emit_mov_reg(c, value, (int)in->temp_src1);
                    zir_canonical_int(c, (uint32_t)value, d->type);
                    ir_emit_mov_reg(c, VREG_0, value);
                } else {
                    ir_emit_mov_reg(c, VREG_0, (int)in->temp_src1);
                }
            }
            ir_emit_jmp(c, f->epilogue_label);
            break;
        case OP_LEA_RIP: {
            const char *name = (const char *)(intptr_t)in->imm64;
            if (!name || !zir_find_decl(b, name, NULL)) {
                return zir_fail_name(b, "address of undeclared symbol", name);
            }
            out.op = OP_MOV_GLOBAL;
            ir_emit(c, out);
            break;
        }
        case OP_MOV_GLOBAL: {
            const char *name = (const char *)(intptr_t)in->imm64;
            const ZcZirDecl *target = name ? zir_find_decl(b, name, NULL) : NULL;
            if (!target || target->kind != ZC_ZIR_DECL_GLOBAL ||
                zir_type_size(target->type) != 8) {
                return zir_fail_name(b, "MOV_GLOBAL target is not an 8-byte global", name);
            }
            int addr = zc_alloc_temp(c);
            ir_emit_mov_global(c, (uint32_t)addr, name);
            ir_emit_deref(c, (int)in->temp_dest, addr);
            break;
        }
        case OP_CVTSD2SS: case OP_CVTTSD2SS: {
            /* Producer f32 temps hold doubles rounded to binary32
             * (spec section 3): round, then widen back.  The internal
             * CVTTSD2SS form instead leaves an ABI float in the low
             * 32 bits, so both producer forms take this path. */
            int rounded = zc_alloc_temp(c);
            ir_emit_cvtsd2ss(c, (uint32_t)rounded, in->temp_src1);
            ir_emit_cvtss2sd(c, in->temp_dest, (uint32_t)rounded);
            break;
        }
        case OP_CVTSS2SD:
            /* Already a double rounded to binary32: widening is a move. */
            ir_emit_fmov(c, in->temp_dest, in->temp_src1);
            break;
        case OP_ADD_IMM: case OP_SUB_IMM:
            if (in->imm64 < -32768 || in->imm64 > 32767) {
                /* Internal emitters carry ADD_IMM/SUB_IMM immediates
                 * in 16 bits; synthesize the wide form instead of
                 * truncating the producer immediate. */
                int imm_temp = zc_alloc_temp(c);
                ir_emit_mov_imm(c, (uint32_t)imm_temp, in->imm64);
                if (in->op == OP_ADD_IMM) {
                    ir_emit_add(c, (int)in->temp_dest, (int)in->temp_src1, imm_temp);
                } else {
                    ir_emit_sub(c, (int)in->temp_dest, (int)in->temp_src1, imm_temp);
                }
            } else {
                ir_emit(c, out);
            }
            break;
        case OP_LOAD_32: {
            /* Registry LOAD_32 zero-extends; the internal form is
             * the signed-int load (RISC-V lw sign-extends). */
            ir_emit(c, out);
            Instr zext = out;
            zext.op = OP_ZEXT32;
            zext.temp_src1 = in->temp_dest;
            zext.temp_src2 = TEMP_NONE;
            ir_emit(c, zext);
            break;
        }
        case OP_STORE_BYTE: case OP_STORE_16:
        case OP_STORE_32: case OP_STORE_64:
            out.temp_src1 = in->temp_src2;
            out.temp_src2 = in->temp_src1;
            ir_emit(c, out);
            break;
        case OP_FMOV_IMM:
            out.imm64 = zir_intern_f64(b, (uint64_t)in->imm64);
            ir_emit(c, out);
            break;
        case OP_PARAM_SAVE_INT: case OP_PARAM_SAVE_FP: case OP_PARAM_LOAD:
        case OP_MOV: case OP_MOV_MEM: case OP_LEA:
        case OP_FLOAD: case OP_FSTORE:
            return zir_fail(b, "loader-internal opcode in producer body");
        default:
            ir_emit(c, out);
            break;
        }
    }
    ir_emit_label(c, f->epilogue_label);
    return true;
}

static bool zir_compile_func(ZirBackend *b, size_t decl_idx) {
    ZeroCCCompiler *c = b->c;
    const ZcZirDecl *d = &b->module->decls[decl_idx];
    size_t fn_idx = b->fn_idx[decl_idx];
    ZeroCCFunction *fn = &c->syms.functions[fn_idx];
    fn->text_offset = c->out.text_section.length;
    c->lowering.current_func_idx = fn_idx;
    zero_cc_reset_func_state(c, fn_idx);
    c->loc.count = 0;
    c->loc.lookup_bound = -1;
    if (c->loc.hash_buckets && c->loc.hash_bucket_count > 0) {
        for (size_t k = 0; k < c->loc.hash_bucket_count; k++) {
            c->loc.hash_buckets[k] = -1;
        }
    }
    c->loc.stack_frame = zc_function_frame_reserve(c, fn->is_ms_abi);
    if (c->opts.stack_protector != 0) {
        c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
        c->loc.canary_offset = c->loc.stack_frame;
    } else {
        c->loc.canary_offset = 0;
    }
    ZirFunc f;
    memset(&f, 0, sizeof(f));
    f.b = b;
    f.decl = d;
    if (d->param_count > 0) {
        f.param_slots = malloc(d->param_count * sizeof(int32_t));
        if (!f.param_slots) return zir_fail(b, "out of memory");
    }
    for (size_t p = 0; p < d->param_count; p++) {
        ZeroCCSym *sym = zero_cc_add_local(c, d->params[p].name,
                                           zir_cc_type(d->params[p].type));
        if (!sym) {
            free(f.param_slots);
            return zir_fail(b, "out of memory registering parameter");
        }
        sym->is_param = true;
        sym->param_reg_idx = (int)p;
        f.param_slots[p] = sym->stack_offset;
    }
    /* Fresh temps and labels allocate above every producer id. */
    uint32_t max_temp = VREG_USER_START;
    uint32_t max_label = 0;
    for (size_t p = 0; p < d->param_count; p++) {
        if (d->params[p].temp >= max_temp) max_temp = d->params[p].temp + 1;
    }
    for (size_t i = 0; i < d->body_count; i++) {
        const Instr *in = &d->body[i];
        uint32_t temps[3] = {in->temp_dest, in->temp_src1, in->temp_src2};
        for (int k = 0; k < 3; k++) {
            if (temps[k] != TEMP_NONE && temps[k] >= max_temp &&
                !(temps[k] & VREG_TAG_BIT)) {
                max_temp = temps[k] + 1;
            }
        }
        if (in->label_idx >= max_label) max_label = in->label_idx + 1;
    }
    c->ir.next_temp_id = (int)max_temp;
    c->ir.next_label = (int)max_label;
    /* Sprint 707 (M3): seed restrict alias groups from producer param
     * !noalias metadata; ir_emit propagates through pointer arithmetic
     * and fills load/store alias_group (explicit instr groups win). */
    memset(c->lowering.temp_alias_group, 0, sizeof(c->lowering.temp_alias_group));
    for (size_t p = 0; p < d->param_count; p++) {
        if (d->params[p].noalias_group != 0 && d->params[p].temp < 256)
            c->lowering.temp_alias_group[d->params[p].temp] =
                d->params[p].noalias_group;
    }
    f.epilogue_label = (uint32_t)c->ir.next_label++;
    c->lowering.epilogue_label = f.epilogue_label;
    ir_emit_label(c, (uint32_t)c->ir.next_label++);
    bool ok = zir_emit_params(&f) && zir_emit_body(&f);
    free(f.param_slots);
    if (!ok) return false;
    if (c->diag.had_error) {
        return zir_fail(b, c->diag.error_msg[0] ? c->diag.error_msg
                                                : "backend error");
    }
    zero_cc_backend_emit_ir(c, fn_idx, false, BE(c) ? BE(c)->conv : NULL);
    fn = &c->syms.functions[fn_idx];
    fn->text_size = c->out.text_section.length - fn->text_offset;
    if (c->diag.had_error) {
        return zir_fail(b, c->diag.error_msg[0] ? c->diag.error_msg
                                                : "backend error");
    }
    return true;
}

bool zc_zir_compile_module(ZeroCCCompiler *c, const ZcZirModule *module,
                           char *err, size_t err_cap) {
    ZirBackend b;
    memset(&b, 0, sizeof(b));
    b.c = c;
    b.module = module;
    b.err = err;
    b.err_cap = err_cap;
    if (err && err_cap > 0) err[0] = '\0';
    if (!c || !module) return zir_fail(&b, "null compiler or module");
    if (zc_target_is_32bit(c)) {
        return zir_fail(&b, "32-bit targets are not yet supported "
                            "by the zir backend entry");
    }
    if (module->target) {
        const char *want = NULL;
        switch (c->tgt.isa) {
        case ISA_X86_64: want = "x86_64"; break;
        case ISA_AARCH64: want = "aarch64"; break;
        case ISA_RISCV64: want = "riscv64"; break;
        default: break;
        }
        if (!want || strcmp(module->target, want) != 0) {
            if (err && err_cap > 0) {
                snprintf(err, err_cap,
                         "zir: module target '%s' does not match the "
                         "selected target", module->target);
            }
            return false;
        }
    }
    size_t n = module->decl_count;
    b.fn_idx = malloc((n ? n : 1) * sizeof(size_t));
    b.rodata_off = calloc(n ? n : 1, sizeof(size_t));
    if (!b.fn_idx || !b.rodata_off) {
        free(b.fn_idx); free(b.rodata_off);
        return zir_fail(&b, "out of memory");
    }
    for (size_t i = 0; i < n; i++) b.fn_idx[i] = (size_t)-1;
    bool ok = zir_register_decls(&b);
    for (size_t i = 0; ok && i < n; i++) {
        if (module->decls[i].kind == ZC_ZIR_DECL_FUNC) {
            ok = zir_compile_func(&b, i);
        }
    }
    free(b.fn_idx);
    free(b.rodata_off);
    return ok;
}

/* Shared driver core: unsupported-option gate, load, backend entry.
 * Frees source; comp stays caller-owned on both paths. */
static int zir_compile_source(ZeroCCCompiler *comp, CompileOptions *opts, const char *input,
                              const char *asm_path, char *source) {
    if (opts->lto || opts->is_pe || opts->is_macho || opts->sanitize_address || opts->sanitize_overflow ||
        opts->sanitize_null || opts->sanitize_vla_bound || opts->sanitize_ptr_overflow || opts->sanitize_bool ||
        opts->stack_protector || opts->profile_generate || opts->profile_use) {
        fprintf(stderr, "zerocc: error: %s: textual IR input does not support LTO, PE/Mach-O, "
                        "sanitizers, stack protector, or profiling yet\n", input);
        free(source); return 1;
    }
    if (opts->dump_ir) comp->opts.dump_ir = 1;
    if (asm_path) {
        comp->asm_st.emit = 1; comp->asm_st.out = fopen(asm_path, "w");
        if (!comp->asm_st.out) { perror("fopen"); free(source); return 1; }
        if (comp->tgt.isa == ISA_AARCH32) fprintf(comp->asm_st.out, "\t.syntax\tunified\n\t.thumb\n");
    }
    ZcZirLoadedModule loaded; char err[512];
    bool ok = zc_zir_load_text(source, strlen(source), input, &loaded, err, sizeof(err));
    free(source);
    if (ok) { ok = zc_zir_compile_module(comp, &loaded.module, err, sizeof(err)); zc_zir_loaded_free(&loaded); }
    if (!ok) { fprintf(stderr, "zerocc: error: %s\n", err); return 1; }
    if (comp->diag.had_error) {
        fprintf(stderr, "Compile error: %s\n", comp->diag.error_msg);
        return 1;
    }
    return 0;
}

int zc_zir_compile_input(ZeroCCCompiler *comp, CompileOptions *opts, const char *input,
                         const char *asm_path, const char *output_path, char *source, ZcZirWriteFn write_fn) {
    if (zir_compile_source(comp, opts, input, asm_path, source)) {
        zero_cc_compiler_free(comp); return 1;
    }
    int rc = write_fn(comp, opts, output_path, NULL);
    zero_cc_compiler_free(comp); return rc;
}

/* Sprint 702: JIT entry. Same load+backend core with comp->jit.mode
 * already set by the caller, so globals/rodata/TLS land in the JIT
 * data layout and zero_cc_execute_jit runs the registered main.
 * Frees source; on failure also frees comp. */
int zc_zir_try_jit_tu(ZeroCCCompiler *comp, CompileOptions *opts,
                      const char *input, char *source) {
    size_t n = input ? strlen(input) : 0;
    if (n < 4 || strcmp(input + n - 4, ".zir") != 0) return 0;
    if (comp->tgt.isa != ISA_X86_64) {
        fprintf(stderr, "zerocc: error: %s: textual IR JIT requires the host "
                        "x86-64 target\n", input);
        free(source); zero_cc_compiler_free(comp); return -1;
    }
    comp->jit.mode = 1;
    if (zir_compile_source(comp, opts, input, NULL, source)) {
        zero_cc_compiler_free(comp); return -1;
    }
    return 1;
}

/* ---- --emit-zir canonicalizer (M1 slice 5, Sprint 639) ---- */

static bool zir_has_suffix(const char *path, const char *suffix) {
    size_t n = path ? strlen(path) : 0;
    size_t m = strlen(suffix);
    return n >= m && strcmp(path + n - m, suffix) == 0;
}

static char *zir_read_input(const char *path, size_t *len_out) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    size_t cap = 65536, len = 0;
    char *buf = malloc(cap);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    for (;;) {
        if (len + 1 >= cap) {
            cap *= 2;
            char *next = realloc(buf, cap);
            if (!next) {
                free(buf);
                fclose(f);
                return NULL;
            }
            buf = next;
        }
        size_t got = fread(buf + len, 1, cap - len - 1, f);
        len += got;
        if (got == 0) break;
    }
    bool bad = ferror(f) != 0;
    fclose(f);
    if (bad) {
        free(buf);
        return NULL;
    }
    buf[len] = '\0';
    *len_out = len;
    return buf;
}

int zc_zir_emit_canonical(CompileOptions *opts) {
    if (!opts || opts->input_count != 1) {
        fprintf(stderr, "zerocc: error: --emit-zir requires exactly one .zir input\n");
        return 1;
    }
    const char *input = opts->input_files[0];
    if (!zir_has_suffix(input, ".zir")) {
        fprintf(stderr, "zerocc: error: %s: --emit-zir requires a .zir input; "
                        "C lowering is not a zir producer\n", input);
        return 1;
    }
    if (opts->emit_object || opts->emit_asm || opts->emit_preproc ||
        opts->run_mode || opts->lto || opts->is_pe || opts->is_macho ||
        opts->is_shared) {
        fprintf(stderr, "zerocc: error: --emit-zir cannot be combined with "
                        "-c, -S, -E, --run, -flto, PE/Mach-O, or -shared\n");
        return 1;
    }
    size_t len = 0;
    char *source = zir_read_input(input, &len);
    if (!source) {
        perror(input);
        return 1;
    }
    ZcZirLoadedModule loaded;
    char err[512];
    bool ok = zc_zir_load_text(source, len, input, &loaded, err, sizeof(err));
    free(source);
    if (!ok) {
        fprintf(stderr, "zerocc: error: %s\n", err);
        return 1;
    }
    /* Print to a scratch stream first: the printer may write partial
     * output before refusing, and canonical output is all-or-nothing. */
    FILE *scratch = tmpfile();
    if (!scratch) {
        perror("tmpfile");
        zc_zir_loaded_free(&loaded);
        return 1;
    }
    ok = zc_zir_print_module(&loaded.module, scratch, err, sizeof(err));
    zc_zir_loaded_free(&loaded);
    if (!ok) {
        fprintf(stderr, "zerocc: error: %s: %s\n", input, err);
        fclose(scratch);
        return 1;
    }
    FILE *out = stdout;
    if (opts->output_file && strcmp(opts->output_file, "-") != 0) {
        out = fopen(opts->output_file, "wb");
        if (!out) {
            perror(opts->output_file);
            fclose(scratch);
            return 1;
        }
    }
    rewind(scratch);
    char chunk[8192];
    size_t got;
    bool write_ok = true;
    while ((got = fread(chunk, 1, sizeof(chunk), scratch)) > 0) {
        if (fwrite(chunk, 1, got, out) != got) {
            write_ok = false;
            break;
        }
    }
    if (ferror(scratch) || fflush(out) != 0) write_ok = false;
    fclose(scratch);
    if (out != stdout) fclose(out);
    if (!write_ok) {
        fprintf(stderr, "zerocc: error: failed writing canonical zir\n");
        return 1;
    }
    return 0;
}
