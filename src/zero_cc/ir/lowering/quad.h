#ifndef ZERO_CC_IR_LOWERING_QUAD_H
#define ZERO_CC_IR_LOWERING_QUAD_H

#include "zero_cc/ir/ir_emit_inline.h"
#include "zero_cc/ir/lowering_state.h"
#include "zero_cc/types/type_info.h"

/* A scalar binary128 rvalue is the address of its 16-byte IEEE object.
 * The existing zero_rt TFmode helpers use the selected target ABI. */
static inline bool zc_ti_is_quad(const ZeroCCCompiler *c, const TypeInfo *ti) {
    return ti && ti->kind != TYPE_KIND_COMPLEX && zc_f128_active(c) &&
           (ti->is_float128 || (zc_long_double_is_binary128(c) && ti->is_long_double));
}
/* Address of a fresh 16-byte frame object holding the constant. */
int zc_emit_f128_const(ZeroCCCompiler *c, uint64_t lo, uint64_t hi);
/* Address of a fresh object holding a copy of the object at src_addr. */
int zc_emit_f128_copy(ZeroCCCompiler *c, int src_addr);
void zc_copy_quad_obj(ZeroCCCompiler *c, int src_addr, int dst_addr);
void zc_init_rv_quad_complex(ZeroCCCompiler *c, int dst, int real);
int zc_new_rv_quad_complex(ZeroCCCompiler *c, int real);
void zc_store_rv_cx_arg(ZeroCCCompiler *c, int dst, int value,
                       const TypeInfo *type, bool is_complex, size_t part_bytes);
/* Integer temp holding one 64-bit half (hi != 0: bits 64..127) of the
 * quad object at obj_addr. */
int zc_f128_half(ZeroCCCompiler *c, int obj_addr, int hi);
int zc_f128_high_word(ZeroCCCompiler *c, int obj_addr);
int zc_f128_significand_bits(ZeroCCCompiler *c, int obj_addr, int high_word);
void zc_f128_store_high_word(ZeroCCCompiler *c, int obj_addr, int high_word);
static inline int zc_f128_sign_shift(const ZeroCCCompiler *c) {
    return zc_rv32_scalar_quad(c) ? 31 : 63;
}
int zc_f128_collect_result(ZeroCCCompiler *c);
void zc_f128_place_result(ZeroCCCompiler *c, int addr);
/* Address of a fresh object holding fn(a, b) for a tf3-style helper. */
int zc_emit_f128_binop(ZeroCCCompiler *c, const char *fn, int a_addr, int b_addr);
/* Integer temp holding the raw result of a tf2 compare helper. */
int zc_emit_f128_cmp_call(ZeroCCCompiler *c, const char *fn, int a_addr, int b_addr);
/* Conversions between an address-form quad object and scalar temps. */
int zc_emit_f128_to_double(ZeroCCCompiler *c, int addr);
int zc_emit_f128_to_float(ZeroCCCompiler *c, int addr);
int zc_soft_divdc3(ZeroCCCompiler *c, const int vals[4]);
void zc_soft_divdc3_parts(ZeroCCCompiler *c, const int vals[4], int out_r, int out_i);
int zc_emit_f128_to_int(ZeroCCCompiler *c, int addr, const TypeInfo *dst_ti);
int zc_emit_f128_to_int_sz(ZeroCCCompiler *c, int addr, size_t dsz, bool uns);
int zc_f128_convert_from(ZeroCCCompiler *c, int addr, int dst_kind,
                         size_t dst_size, bool dst_unsigned,
                         bool dst_is_half, bool dst_is_bf16);
int zc_f128_convert_from_zt(ZeroCCCompiler *c, int addr, const ZeroCCType *dst);
int zc_f128_convert_from_ti(ZeroCCCompiler *c, int addr, const TypeInfo *dst);
int zc_emit_f128_to_bool(ZeroCCCompiler *c, int addr);
int zc_emit_f128_from_double(ZeroCCCompiler *c, int fp_temp);
int zc_emit_f128_from_float(ZeroCCCompiler *c, int fp_temp);
int zc_emit_f128_from_int(ZeroCCCompiler *c, int int_temp, const TypeInfo *src_ti);
/* Convert an already-lowered temp (form described by ti and the
 * last_expr_is_* flags) to an address-form quad object. */
int zc_f128_convert_temp(ZeroCCCompiler *c, int temp, const TypeInfo *ti);
/* Lower an expression and return the address of an address-form quad
 * object holding its value, converting double/float/int/__int128
 * results through the tf helpers. Sets expr.is_float = 0. */
int zc_f128_lower_value(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref);

/* Sprint 1430: _Complex _Float128 on x86-64 (two binary128 parts). */
bool zc_cx_f128_el_ti(const ZeroCCCompiler *c, const TypeInfo *el);
bool zc_cx_f128_el_zt(const ZeroCCCompiler *c, const ZeroCCType *el);
int zc_cx_f128_part_addr(ZeroCCCompiler *c, int addr, int imag);
int zc_cx_f128_new_obj(ZeroCCCompiler *c);
void zc_cx_f128_store_parts(ZeroCCCompiler *c, int dst, int real, int imag);
void zc_cx_f128_operand_parts(ZeroCCCompiler *c, int temp,
                              const TypeInfo *ti, int is_float,
                              int *real, int *imag);
void zc_cx_f128_convert_store(ZeroCCCompiler *c, int dst, int temp,
                              const TypeInfo *ti, int is_float);
int zc_cx_f128_binop(ZeroCCCompiler *c, uint32_t cop,
                     int ltemp, const TypeInfo *lti, int lfloat,
                     int rtemp, const TypeInfo *rti, int rfloat);
int zc_cx_f128_conj(ZeroCCCompiler *c, int addr);
int zc_cx_f128_truth(ZeroCCCompiler *c, int addr);

void zc_spill_fp_quad_slots(ZeroCCCompiler *c, const int *addrs, int nargs, int *args, int32_t *slots);
void zc_rv64_spill_quad_arg(ZeroCCCompiler *c, int src, bool unnamed, int gp_cap,
                            int *gp, int *stack, int *idx, int32_t *off, uint8_t *pos);

static inline void zc_register_fp_helper(ZeroCCCompiler *c, const char *fn) {
    if (c->syms.function_count < ZERO_CC_MAX_FUNCTIONS &&
        !zero_cc_find_function(c, fn)) {
        ZeroCCFunction *zfn = &c->syms.functions[c->syms.function_count++];
        memset(zfn, 0, sizeof(*zfn));
        snprintf(zfn->name, sizeof(zfn->name), "%s", fn);
        zfn->text_offset = 0;
        zfn->returns_struct = false;
        zfn->ret_struct_sz = 0;
        zfn->is_prototype = true;
        zfn->has_prototype = false;
        zfn->is_external = true;
        zfn->is_variadic = false;
    }
}

static inline void zc_emit_fp_helper_slots(ZeroCCCompiler *c, const int32_t *slots, int nfp) {
    for (int h = 0; h < nfp && h < 16; h++) {
        ir_emit_call_fpslot(c, (uint8_t)((slots[h] >> 24) & 0xFF), slots[h] & ZC_FPSLOT_OFF_MASK);
    }
}

/* Patch the just-emitted OP_CALL (counted args already in place). */
static inline void zc_patch_fp_helper_call(ZeroCCCompiler *c, int nargs, int arg0, int arg1,
                               int is_fp, int fp_count) {
    if (ir_get_count(c) == 0) return;
    Instr *ci = (Instr *)&ir_get_buffer(c)[ir_get_count(c) - 1];
    ci->temp_dest = (uint32_t)nargs;
    ci->temp_src1 = (uint32_t)arg0;
    ci->temp_src2 = (uint32_t)arg1;
    ci->imm = IR_CALL_ARG01_REG;
    ci->cond = is_fp ? 1 : 0;
    ci->width = is_fp ? 1 : 0;
    ci->call_fp_regs = (uint8_t)fp_count;
}

#endif
