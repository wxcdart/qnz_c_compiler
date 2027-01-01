/* AST Lowering - Cast Lowering (AST to IR) (Sprint 114: extracted from lowering/binop.c) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"

/* Pre-round a non-negative-or-negative int64 so that int64 -> double -> float
 * rounds once, like gcc's direct int64 -> float.  A double holds 53 bits, so
 * a value with more than 53 significant bits is rounded twice (a tie in the
 * double step can flip the float result by one ulp).  For |v| > 2^53 the low
 * 11 bits are cleared and, if any were set, bit 10 is set (round-to-odd
 * "jam").  Bits 10..62 still fit a double exactly, and every float rounding
 * boundary is a multiple of 2^28, so v and the jammed value fall on the same
 * side of every boundary.  Values with |v| <= 2^53 pass through unchanged. */
int lower_int64_jam_for_float(ZeroCCCompiler *c, int v) {
    int res = zc_alloc_temp(c);
    ir_emit_mov_reg(c, res, v);
    uint16_t l_neg = c->ir.next_label++;
    uint16_t l_jam = c->ir.next_label++;
    uint16_t l_done = c->ir.next_label++;
    int hi = zc_alloc_temp(c);
    ir_emit_mov_imm(c, hi, 1LL << 53);
    int gt = zc_alloc_temp(c);
    ir_emit_cmp(c, v, hi);
    ir_emit_cond_set(c, gt, CC_GT);
    ir_emit_je(c, (uint32_t)gt, l_neg);
    ir_emit_jmp(c, l_jam);
    ir_emit_label(c, l_neg);
    int lo = zc_alloc_temp(c);
    ir_emit_mov_imm(c, lo, -(1LL << 53));
    int lt = zc_alloc_temp(c);
    ir_emit_cmp(c, v, lo);
    ir_emit_cond_set(c, lt, CC_LT);
    ir_emit_je(c, (uint32_t)lt, l_done);
    ir_emit_label(c, l_jam);
    int low_mask = zc_alloc_temp(c);
    ir_emit_mov_imm(c, low_mask, 0x7FFLL);
    int low = zc_alloc_temp(c);
    ir_emit_and(c, low, v, low_mask);
    int high_mask = zc_alloc_temp(c);
    ir_emit_mov_imm(c, high_mask, ~0x7FFLL);
    int cleared = zc_alloc_temp(c);
    ir_emit_and(c, cleared, v, high_mask);
    ir_emit_mov_reg(c, res, cleared);
    int zero = zc_alloc_temp(c);
    ir_emit_mov_imm(c, zero, 0);
    int nz = zc_alloc_temp(c);
    ir_emit_cmp(c, low, zero);
    ir_emit_cond_set(c, nz, CC_NE);
    ir_emit_je(c, (uint32_t)nz, l_done);
    int jam_bit = zc_alloc_temp(c);
    ir_emit_mov_imm(c, jam_bit, 0x400LL);
    ir_emit_or(c, res, cleared, jam_bit);
    ir_emit_label(c, l_done);
    return res;
}

int lower_expr_cast(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node) {
        TypeInfo *cast_ti = ast_node_get_typeinfo(c, node);
        bool target_is_float = type_is_floating(cast_ti);
        ZeroCCASTNode *cast_src = zero_cc_ast_get(arena, node->left);
        /* C23 decimal casts: intercepted before everything else (the
         * literal shortcut below would read a decimal literal as a
         * double, and the scalar paths would reinterpret BID bits). */
        if (zc_dec_active(c)) {
            TypeInfo *src_ti_d = cast_src ? ast_node_get_typeinfo(c, cast_src) : NULL;
            int dw = zc_dec_width_ti(cast_ti);
            int sw = zc_dec_width_ti(src_ti_d);
            if (dw) {
                int r = zc_dec_lower_value(c, arena, node->left, dw);
                c->expr.is_float = (dw == 64);
                return r;
            }
            if (sw) {
                int v = lower_expr(c, arena, node->left);
                if (!cast_ti) { c->expr.is_float = (sw == 64); return v; }
                int r = zc_dec_to_value_ti(c, v, sw, cast_ti);
                return r;
            }
        }
        /* __float128 casts (quad model, x86-64). Intercepted before
         * everything else: the NODE_FLOAT->int constant shortcut below
         * reads the literal as a double (wrong for quad literals, e.g.
         * (long)9223372036854775806.0Q would saturate), and the scalar
         * paths would read the low double half of a quad object. */
        if (zc_f128_active(c)) {
            TypeInfo *src_ti_c = cast_src ? ast_node_get_typeinfo(c, cast_src) : NULL;
            if (zc_ti_is_quad(c, cast_ti)) {
                int r = zc_f128_lower_value(c, arena, node->left);
                c->expr.is_float = 0;
                return r;
            }
            if (zc_ti_is_quad(c, src_ti_c)) {
                int addr = lower_expr(c, arena, node->left);
                c->expr.is_float = 0;
                if (!cast_ti) return addr;
                if (cast_ti->is_half && cast_ti->kind == TYPE_KIND_SHORT) {
                    /* quad -> _Float16: through the exact double value,
                     * then the single-rounding half conversion. */
                    int d = zc_emit_f128_to_double(c, addr);
                    int hb = zc_alloc_temp(c);
                    zc_emit_cvtd2h(c, (uint32_t)hb, (uint32_t)d);
                    int hr = zc_alloc_temp(c);
                    zc_emit_cvth2d(c, (uint32_t)hr, (uint32_t)hb);
                    c->expr.is_float = 1;
                    return hr;
                }
                if (cast_ti->is_bf16 && cast_ti->kind == TYPE_KIND_SHORT) {
                    int d = zc_emit_f128_to_double(c, addr);
                    int hb = zc_alloc_temp(c);
                    zc_emit_cvtd2bf(c, (uint32_t)hb, (uint32_t)d);
                    int hr = zc_alloc_temp(c);
                    zc_emit_cvtbf2d(c, (uint32_t)hr, (uint32_t)hb);
                    c->expr.is_float = 1;
                    return hr;
                }
                if (cast_ti->kind == TYPE_KIND_COMPLEX) {
                    /* Sprint 974: scalar binary128 -> _Complex is
                     * (value, 0), not an integer conversion of the
                     * quad object address. */
                    const TypeInfo *cel = cast_ti->details.array.base;
                    size_t cesz = cel ? type_size(cel) : 8;
                    int c_half = zc_cx_elem_half_ti(cel);
                    bool is_target_fp = cel ? zc_cx_elem_fp_ti(cel) : true;
                    if (is_target_fp && c_half == 0 && cesz != 4 && cesz != 8 && cesz != 16) cesz = 8;
                    if (is_target_fp && (zc_rv_cx_quad_storage(c, cesz) ||
                                         zc_cx_f128_el_ti(c, cel)))
                        return zc_new_rv_quad_complex(c, addr);
                    int model = (c->tgt.isa == ISA_AARCH64)
                        ? zc_cx_quad_to_double(c, addr)
                        : zc_emit_f128_to_double(c, addr);
                    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                    c->loc.stack_frame = (c->loc.stack_frame + (int32_t)(cesz * 2) + 7) & ~7;
                    int32_t coff = c->loc.stack_frame;
                    int ca = zc_alloc_temp(c);
                    ir_emit_lea(c, ca, BE(c)->fp_reg, -coff);
                    int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)cesz);
                    int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, ca, o2);
                    if (is_target_fp) {
                        int zr = zc_alloc_temp(c);
                        ir_emit_fmov_imm(c, (uint32_t)zr, (int64_t)zc_rodata_double_offset(c, 0.0));
                        zc_cx_store_fp_part(c, ca, model, cesz, c_half);
                        zc_cx_store_fp_part(c, a2, zr, cesz, c_half);
                    } else {
                        int tr = zc_alloc_temp(c);
                        ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = tr, .temp_src1 = model, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                        int zi = zc_alloc_temp(c); ir_emit_mov_imm(c, zi, 0);
                        if (cesz == 1) { ir_emit_store_byte(c, tr, ca); ir_emit_store_byte(c, zi, a2); }
                        else if (cesz == 2) { ir_emit_store_16(c, tr, ca); ir_emit_store_16(c, zi, a2); }
                        else if (cesz == 4) { ir_emit_store_32(c, tr, ca); ir_emit_store_32(c, zi, a2); }
                        else { ir_emit_store_64(c, tr, ca); ir_emit_store_64(c, zi, a2); }
                    }
                    c->expr.is_float = 0;
                    return ca;
                }
                switch (cast_ti->kind) {
                    case TYPE_KIND_DOUBLE: {
                        /* Also covers (long double)quad: the long-double
                         * model value is a double, so the exact quad ->
                         * double conversion is the right value. */
                        int r = zc_emit_f128_to_double(c, addr);
                        c->expr.is_float = 1;
                        return r;
                    }
                    case TYPE_KIND_FLOAT: {
                        int r = zc_emit_f128_to_float(c, addr);
                        c->expr.is_float = 1;
                        return r;
                    }
                    case TYPE_KIND_BOOL: {
                        int r = zc_emit_f128_to_bool(c, addr);
                        c->expr.is_float = 0;
                        return r;
                    }
                    case TYPE_KIND_VOID:
                        return addr;
                    default: {
                        int r = zc_emit_f128_to_int(c, addr, cast_ti);
                        c->expr.is_float = 0;
                        return r;
                    }
                }
            }
        }
        if (cast_src && cast_src->tag == NODE_FLOAT && !target_is_float &&
            !(cast_ti && cast_ti->kind == TYPE_KIND_INT128) &&
            !(cast_ti && cast_ti->is_half) &&
            !(cast_ti && cast_ti->is_bf16) &&
            !(cast_ti && cast_ti->kind == TYPE_KIND_COMPLEX)) {
            double f = cast_src->float_val;
            int64_t ival;
            size_t sz = cast_ti ? type_size(cast_ti) : 4;
            bool is_u = cast_ti && (cast_ti->modifiers & TYPE_MOD_UNSIGNED);
            if (cast_ti && cast_ti->kind == TYPE_KIND_BOOL) {
                /* float constant -> _Bool is value != 0.0, not truncation. */
                ival = (f != 0.0) ? 1 : 0;
            } else if (sz == 4 && !is_u) {
                if (f >= 2147483647.0) ival = 2147483647;
                else if (f <= -2147483648.0) ival = -2147483648LL;
                else ival = (int32_t)f;
            } else if (sz == 4 && is_u) {
                if (f >= 4294967295.0) ival = 4294967295ULL;
                else if (f <= 0.0) ival = 0;
                else ival = (uint32_t)f;
            } else if (sz == 8 && !is_u) {
                if (f >= 9223372036854775807.0) ival = 9223372036854775807LL;
                else if (f <= -9223372036854775808.0) ival = (-9223372036854775807LL - 1);
                else ival = (int64_t)f;
            } else if (sz == 8 && is_u) {
                if (f >= 18446744073709551615.0) ival = (int64_t)18446744073709551615ULL;
                else if (f <= 0.0) ival = 0;
                else ival = (int64_t)(uint64_t)f;
            } else if (sz == 1 && !is_u) {
                if (f >= 127.0) ival = 127;
                else if (f <= -128.0) ival = -128;
                else ival = (int8_t)f;
            } else if (sz == 1 && is_u) {
                if (f >= 255.0) ival = 255;
                else if (f <= 0.0) ival = 0;
                else ival = (uint8_t)f;
            } else if (sz == 2 && !is_u) {
                if (f >= 32767.0) ival = 32767;
                else if (f <= -32768.0) ival = -32768;
                else ival = (int16_t)f;
            } else if (sz == 2 && is_u) {
                if (f >= 65535.0) ival = 65535;
                else if (f <= 0.0) ival = 0;
                else ival = (uint32_t)f;
            } else {
                ival = (int64_t)f;
            }
            int int_res_temp = zc_alloc_temp(c);
            ir_emit_mov_imm(c, int_res_temp, ival);
            c->expr.is_float = 0;
            return int_res_temp;
        }
        int result = lower_expr(c, arena, node->left);
        if (cast_ti && cast_ti->is_half && cast_ti->kind == TYPE_KIND_SHORT && result != TEMP_NONE) {
            /* cast to _Float16: round through binary16, rvalue stays a double. */
            if (!c->expr.is_float) {
                TypeInfo *src_ti_h = cast_src ? ast_node_get_typeinfo(c, cast_src) : NULL;
                if (c->expr.is_128 &&
                    src_ti_h && src_ti_h->kind == TYPE_KIND_INT128) {
                    /* __int128 source: a raw cvtsi2sd reads only the low
                     * 64 bits of the GPR128 temp (2^70 converted as 0).
                     * Convert through the 128-bit helper to a correctly
                     * rounded double first; the double -> half step below
                     * is then the only rounding that matters (a 53-bit
                     * intermediate is exact for an 11-bit target). */
                    result = zc_emit_128_to_fp(c, result, type_is_unsigned(src_ti_h), false);
                } else {
                    int hf = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)hf, (uint32_t)result);
                    result = hf;
                }
            }
            int hb = zc_alloc_temp(c);
            zc_emit_cvtd2h(c, (uint32_t)hb, (uint32_t)result);
            int hr = zc_alloc_temp(c);
            zc_emit_cvth2d(c, (uint32_t)hr, (uint32_t)hb);
            c->expr.is_float = 1;
            return hr;
        }
        if (cast_ti && cast_ti->is_bf16 && cast_ti->kind == TYPE_KIND_SHORT && result != TEMP_NONE) {
            /* cast to __bf16: round through bfloat16, rvalue stays a double. */
            if (!c->expr.is_float) {
                TypeInfo *src_ti_h = cast_src ? ast_node_get_typeinfo(c, cast_src) : NULL;
                if (c->expr.is_128 &&
                    src_ti_h && src_ti_h->kind == TYPE_KIND_INT128) {
                    /* __int128 source: same low-64-bit truncation as the
                     * _Float16 branch above; go through the 128-bit
                     * helper to a correctly rounded double first. */
                    result = zc_emit_128_to_fp(c, result, type_is_unsigned(src_ti_h), false);
                } else {
                    int hf = zc_alloc_temp(c);
                    ir_emit_cvtsi2sd(c, (uint32_t)hf, (uint32_t)result);
                    result = hf;
                }
            }
            int hb = zc_alloc_temp(c);
            zc_emit_cvtd2bf(c, (uint32_t)hb, (uint32_t)result);
            int hr = zc_alloc_temp(c);
            zc_emit_cvtbf2d(c, (uint32_t)hr, (uint32_t)hb);
            c->expr.is_float = 1;
            return hr;
        }
        /* Scalar -> vector cast (GCC requires matching sizes): the vector's bit
         * pattern is the low sizeof(vector) bytes of the scalar value.
         * The result must be a fresh vector object in ADDRESS form
         * (vector expressions are always address form) - e.g.
         * `(V2HI)0` / `(V2SI)(long long)x` in c-torture
         * execute/20050316-1/-3. */
        {
            ZeroCCASTNode *csrc2 = zero_cc_ast_get(arena, node->left);
            TypeInfo *cst2 = csrc2 ? ast_node_get_typeinfo(c, csrc2) : NULL;
            /* A complex operand in address form converts to _Bool by
             * testing both parts, not by testing the address. Other
             * scalar casts use the real part. */
            if (cst2 && cst2->kind == TYPE_KIND_COMPLEX && cast_ti &&
                cast_ti->kind != TYPE_KIND_COMPLEX &&
                (cast_ti->kind == TYPE_KIND_BOOL ||
                 type_is_floating(cast_ti) || type_is_integer(cast_ti))) {
                return zc_complex_to_scalar(c, result, cst2,
                                            type_is_floating(cast_ti),
                                            cast_ti->kind == TYPE_KIND_BOOL,
                                            type_size(cast_ti),
                                            type_is_unsigned(cast_ti));
            }
            /* C99 6.5.4: cast to a complex type.  A scalar operand
             * becomes (value, 0); a complex operand is copied.  The
             * result is a fresh address-form complex object. */
            if (cast_ti && cast_ti->kind == TYPE_KIND_COMPLEX) {
                const TypeInfo *cel = cast_ti->details.array.base;
                size_t cesz = cel ? type_size(cel) : 8;
                int c_half = zc_cx_elem_half_ti(cel);
                bool is_target_fp = cel ? zc_cx_elem_fp_ti(cel) : true;
                if (is_target_fp && c_half == 0 && cesz != 4 && cesz != 8 && cesz != 16) cesz = 8; /* LD stride 16 */
                if (is_target_fp && zc_cx_f128_el_ti(c, cel)) {
                    int dst = zc_cx_f128_new_obj(c);
                    zc_cx_f128_convert_store(c, dst, result, cst2,
                                             c->expr.is_float);
                    return dst;
                }
                if (is_target_fp && zc_rv_cx_quad_storage(c, cesz) &&
                    (!cst2 || cst2->kind != TYPE_KIND_COMPLEX))
                    return zc_new_rv_quad_complex(c, zc_f128_convert_temp(c, result, cst2));
                c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
                c->loc.stack_frame = (c->loc.stack_frame + (int32_t)(cesz * 2) + 7) & ~7;
                int32_t coff = c->loc.stack_frame;
                int ca = zc_alloc_temp(c);
                ir_emit_lea(c, ca, BE(c)->fp_reg, -coff);
                int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)cesz);
                int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, ca, o2);
                if (cst2 && cst2->kind == TYPE_KIND_COMPLEX) {
                    const TypeInfo *src_el = cst2->details.array.base;
                    size_t sesz = src_el ? type_size(src_el) : 8;
                    int s_half = zc_cx_elem_half_ti(src_el);
                    bool is_src_fp = src_el ? zc_cx_elem_fp_ti(src_el) : true;
                    if (is_src_fp && s_half == 0 && sesz != 4 && sesz != 8 && sesz != 16) sesz = 8; /* LD stride 16 */
                    if (is_target_fp && is_src_fp && cesz == sesz && zc_rv_cx_quad_storage(c, cesz)) {
                        zc_emit_mem_copy(c, result, ca, 32);
                        c->expr.is_float = 0;
                        return ca;
                    }
                    int sr = zc_alloc_temp(c), si = zc_alloc_temp(c);
                    int so2 = zc_alloc_temp(c); ir_emit_mov_imm(c, so2, (int)sesz);
                    int sa2 = zc_alloc_temp(c); ir_emit_add(c, sa2, result, so2);
                    if (is_src_fp) {
                        sr = zc_cx_load_fp_part(c, result, sesz, s_half);
                        si = zc_cx_load_fp_part(c, sa2, sesz, s_half);
                    } else {
                        if (sesz == 1) { ir_emit_load_byte(c, sr, result); ir_emit_load_byte(c, si, sa2); }
                        else if (sesz == 2) { ir_emit_load_16(c, sr, result); ir_emit_load_16(c, si, sa2); }
                        else if (sesz == 4) { ir_emit_load_32(c, sr, result); ir_emit_load_32(c, si, sa2); }
                        else { ir_emit_deref(c, sr, result); ir_emit_deref(c, si, sa2); }
                    }
                    int tr = sr, ti = si;
                    if (is_target_fp && !is_src_fp) {
                        tr = zc_alloc_temp(c); ir_emit_cvtsi2sd(c, (uint32_t)tr, (uint32_t)sr);
                        ti = zc_alloc_temp(c); ir_emit_cvtsi2sd(c, (uint32_t)ti, (uint32_t)si);
                    } else if (!is_target_fp && is_src_fp) {
                        tr = zc_alloc_temp(c); ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = tr, .temp_src1 = sr, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                        ti = zc_alloc_temp(c); ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = ti, .temp_src1 = si, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                    }
                    if (is_target_fp) {
                        zc_cx_store_fp_part(c, ca, tr, cesz, c_half);
                        zc_cx_store_fp_part(c, a2, ti, cesz, c_half);
                    } else {
                        if (cesz == 1) { ir_emit_store_byte(c, tr, ca); ir_emit_store_byte(c, ti, a2); }
                        else if (cesz == 2) { ir_emit_store_16(c, tr, ca); ir_emit_store_16(c, ti, a2); }
                        else if (cesz == 4) { ir_emit_store_32(c, tr, ca); ir_emit_store_32(c, ti, a2); }
                        else { ir_emit_store_64(c, tr, ca); ir_emit_store_64(c, ti, a2); }
                    }
                } else {
                    int tr = result;
                    if (is_target_fp && !c->expr.is_float) {
                        tr = zc_emit_int_to_double(c, result, cst2);
                    } else if (!is_target_fp && c->expr.is_float) {
                        tr = zc_alloc_temp(c);
                        ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = tr, .temp_src1 = result, .temp_src2 = TEMP_NONE, .imm = 0, .label_idx = 0});
                    }
                    if (is_target_fp) {
                        int zr = zc_alloc_temp(c);
                        ir_emit_fmov_imm(c, (uint32_t)zr, (int64_t)zc_rodata_double_offset(c, 0.0));
                        zc_cx_store_fp_part(c, ca, tr, cesz, c_half);
                        zc_cx_store_fp_part(c, a2, zr, cesz, c_half);
                    } else {
                        int zi = zc_alloc_temp(c); ir_emit_mov_imm(c, zi, 0);
                        if (cesz == 1) { ir_emit_store_byte(c, tr, ca); ir_emit_store_byte(c, zi, a2); }
                        else if (cesz == 2) { ir_emit_store_16(c, tr, ca); ir_emit_store_16(c, zi, a2); }
                        else if (cesz == 4) { ir_emit_store_32(c, tr, ca); ir_emit_store_32(c, zi, a2); }
                        else { ir_emit_store_64(c, tr, ca); ir_emit_store_64(c, zi, a2); }
                    }
                }
                int caddr = zc_alloc_temp(c);
                ir_emit_lea(c, caddr, BE(c)->fp_reg, -coff);
                c->expr.is_float = 0;
                return caddr;
            }
            if (cast_ti && type_is_vector(cast_ti) && (!cst2 || !type_is_vector(cst2))) {
                size_t vsz = type_size(cast_ti);
                if (vsz > 0 && vsz <= 128) {
                    c->loc.stack_frame = (c->loc.stack_frame + (int32_t)vsz + 7) & ~7;
                    int32_t voff = c->loc.stack_frame;
                    const TypeInfo *el2 = cast_ti->details.array.base;
                    bool efl = el2 && type_is_floating(el2);
                    if (efl && !c->expr.is_float) {
                        int convf = zc_alloc_temp(c);
                        ir_emit_cvtsi2sd(c, (uint32_t)convf, (uint32_t)result);
                        result = convf;
                        c->expr.is_float = 1;
                    }
                    size_t sz = (vsz <= 8) ? vsz : 8;
                    if (efl) {
                        if (sz == 4) {
                            int fa = zc_alloc_temp(c);
                            ir_emit_lea(c, fa, TEMP_NONE, -voff);
                            ir_emit_vstoress(c, (uint32_t)fa, (uint32_t)result);
                        } else {
                            ir_emit_fstore(c, (uint32_t)result, TEMP_NONE, -voff);
                        }
                    } else {
                        if (sz == 1) ir_emit_store_byte(c, (uint32_t)result, (uint32_t)voff);
                        else if (sz == 2) {
                            int a2 = zc_alloc_temp(c);
                            ir_emit_lea(c, a2, TEMP_NONE, -voff);
                            ir_emit_store_16(c, (uint32_t)result, (uint32_t)a2);
                        } else if (sz == 4) {
                            int a2 = zc_alloc_temp(c);
                            ir_emit_lea(c, a2, TEMP_NONE, -voff);
                            ir_emit_store_32(c, (uint32_t)result, (uint32_t)a2);
                        } else {
                            ir_emit_store(c, (uint32_t)result, BE(c)->fp_reg, -voff);
                        }
                    }
                    /* Any bytes beyond the scalar's width (only possible
                     * when the vector is wider than the source type) are
                     * zero. */
                    if (vsz > sz) {
                        int zt = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, zt, 0);
                        for (size_t off = sz; off < vsz; off += 8) {
                            size_t rem = vsz - off;
                            if (rem >= 8) {
                                ir_emit_store(c, (uint32_t)zt, BE(c)->fp_reg, -(int32_t)(voff - (int32_t)off));
                            } else {
                                int a2 = zc_alloc_temp(c);
                                ir_emit_lea(c, a2, TEMP_NONE, -(int32_t)(voff - (int32_t)off));
                                if (rem >= 4) ir_emit_store_32(c, (uint32_t)zt, (uint32_t)a2);
                                else if (rem >= 2) ir_emit_store_16(c, (uint32_t)zt, (uint32_t)a2);
                                else ir_emit_store_byte(c, (uint32_t)zt, (uint32_t)a2);
                            }
                        }
                    }
                    int vaddr2 = zc_alloc_temp(c);
                    ir_emit_lea(c, vaddr2, BE(c)->fp_reg, -voff);
                    c->expr.is_float = 0;
                    return vaddr2;
                }
            }
        }
        /* Vector -> same-size scalar cast (GCC requires matching sizes):
         * the vector lowers to the ADDRESS of the vector object; read
         * the whole vector as one scalar value of the target width.
         * Float targets use the FP load (widening in the double model). */
        {
            ZeroCCASTNode *csrc = zero_cc_ast_get(arena, node->left);
            TypeInfo *cst = csrc ? ast_node_get_typeinfo(c, csrc) : NULL;
            if (cst && type_is_vector(cst) && cast_ti && !type_is_vector(cast_ti)) {
                size_t wsz = type_size(cast_ti);
                int wv = zc_alloc_temp(c);
                if (target_is_float) {
                    if (wsz == 8) { ir_emit_vloadsd(c, (uint32_t)wv, (uint32_t)result); c->expr.is_float = 1; }
                    else { ir_emit_vloadss(c, (uint32_t)wv, (uint32_t)result); c->expr.is_float = 1; }
                } else {
                    if (wsz == 1) ir_emit_load_byte(c, wv, result);
                    else if (wsz == 2) ir_emit_load_16(c, wv, result);
                    else if (wsz == 4) ir_emit_load_32(c, wv, result);
                    else ir_emit_deref(c, wv, result);
                    c->expr.is_float = 0;
                }
                result = wv;
            }
        }
        if (target_is_float && !c->expr.is_float && c->expr.is_128 &&
            !(cast_ti && (cast_ti->is_half || cast_ti->is_bf16))) {
            /* __int128 -> float/double: the helper reads both halves. */
            ZeroCCASTNode *s128 = zero_cc_ast_get(arena, node->left);
            TypeInfo *t128 = s128 ? ast_node_get_typeinfo(c, s128) : NULL;
            return zc_emit_128_to_fp(c, result, t128 && type_is_unsigned(t128),
                                     cast_ti && cast_ti->kind == TYPE_KIND_FLOAT);
        }
        if (target_is_float) {
            if (!c->expr.is_float) {
                /* int/pointer -> float/double: convert (C9). Previously
                 * this case fell through and returned the raw integer
                 * bits as if they were a double bit pattern (int 3 ->
                 * 3.0e-323), with expr.is_float left 0 so callers
                 * (e.g. the call-argument path) took the integer route.
                 *
                 * 64-bit *unsigned* sources (unsigned long / size_t /
                 * pointers on LP64) need the two-term form: cvtsi2sd
                 * reads the bits as *signed*, so values with the high
                 * bit set come out as (v - 2^64); add back 2^64 scaled
                 * by the top bit:  r = cvtsi2sd(v) + (double)(v >> 63) * 2^64. */
                ZeroCCASTNode *cast_src = zero_cc_ast_get(arena, node->left);
                TypeInfo *src_ti = cast_src ? ast_node_get_typeinfo(c, cast_src) : NULL;
                bool src_u64 = src_ti && type_size(src_ti) == 8 &&
                    ((src_ti->kind == TYPE_KIND_LONG && (src_ti->modifiers & TYPE_MOD_UNSIGNED) != 0) ||
                     src_ti->kind == TYPE_KIND_POINTER);
                /* 64-bit unsigned int literal (ULL/UL suffix): semantic
                 * analysis types every int literal plain 'int', so fall
                 * back to the stored suffix (bit0=u, bit1=l, bit2=ll). */
                if (!src_u64 && cast_src && cast_src->tag == NODE_INT &&
                    (cast_src->flags & 0x1) && (cast_src->flags & 0x6)) {
                    src_u64 = true;
                }
                if (zc_target_is_32bit(c)) {
                    /* One signed word per cvtsi2sd: wide and unsigned sources
                     * are composed in wide32.c. */
                    result = zc_emit_int_to_double_node(c, arena, node->left, result, false);
                } else if (src_u64) {
                    /* Standard uint64 -> double IEEE-754 conversion:
                     * If high bit is not set (result >= 0), cvtsi2sd directly.
                     * If high bit is set (< 0), compute ((result >> 1) | (result & 1)) * 2.0
                     * to preserve the sticky bit and avoid double-rounding. */
                    int zero_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, zero_temp, 0);
                    int is_ge = zc_alloc_temp(c);
                    ir_emit_cmp(c, result, zero_temp);
                    ir_emit_cond_set(c, is_ge, CC_GE);

                    int fp_res = zc_alloc_temp(c);
                    uint16_t neg_label = c->ir.next_label++;
                    uint16_t done_label = c->ir.next_label++;

                    ir_emit_je(c, (uint32_t)is_ge, neg_label);

                    /* Positive (high bit clear): */
                    int pos_d = zc_alloc_temp(c);
                    int pos_src = result;
                    if (cast_ti && type_size(cast_ti) == 4) pos_src = lower_int64_jam_for_float(c, result);
                    ir_emit_cvtsi2sd(c, (uint32_t)pos_d, (uint32_t)pos_src);
                    ir_emit_fmov(c, (uint32_t)fp_res, (uint32_t)pos_d);
                    ir_emit_jmp(c, done_label);

                    /* Negative (high bit set): */
                    ir_emit_label(c, neg_label);
                    int one_temp = zc_alloc_temp(c);
                    ir_emit_mov_imm(c, one_temp, 1);
                    int odd_temp = zc_alloc_temp(c);
                    ir_emit_and(c, odd_temp, result, one_temp);

                    int shr_temp = zc_alloc_temp(c);
                    ir_emit(c, (Instr){.op = OP_SHR, .temp_dest = shr_temp,
                        .temp_src1 = result, .temp_src2 = one_temp});

                    int adj_temp = zc_alloc_temp(c);
                    ir_emit_or(c, adj_temp, shr_temp, odd_temp);

                    int half_d = zc_alloc_temp(c);
                    if (cast_ti && type_size(cast_ti) == 4) adj_temp = lower_int64_jam_for_float(c, adj_temp);
                    ir_emit_cvtsi2sd(c, (uint32_t)half_d, (uint32_t)adj_temp);

                    int double_d = zc_alloc_temp(c);
                    ir_emit_fadd(c, (uint32_t)double_d, (uint32_t)half_d, (uint32_t)half_d);
                    ir_emit_fmov(c, (uint32_t)fp_res, (uint32_t)double_d);

                    ir_emit_label(c, done_label);
                    c->expr.is_float = 1;
                    result = fp_res;
                } else {
                    int fp_res = zc_alloc_temp(c);
                    int sc_src = result;
                    if (cast_ti && type_size(cast_ti) == 4 && (!src_ti || type_size(src_ti) == 8))
                        sc_src = lower_int64_jam_for_float(c, result);
                    ir_emit_cvtsi2sd(c, (uint32_t)fp_res, (uint32_t)sc_src);
                    c->expr.is_float = 1;
                    result = fp_res;
                }
            }
            if (cast_ti && type_size(cast_ti) == 4) {
                /* Explicit cast to float: round double to single precision.
                 * Promoted AArch32 parameters can leave the frame counter
                 * at zero, but the backend still owns the GPR save area. */
                int addr = zc_alloc_temp(c);
                if (c->tgt.isa == ISA_AARCH32 && c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
                    c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
                c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
                c->loc.stack_frame += 8;
                int32_t off = c->loc.stack_frame;
                ir_emit_lea(c, addr, BE(c)->fp_reg, -off);
                ir_emit_vstoress(c, addr, result);
                int rounded = zc_alloc_temp(c);
                ir_emit_vloadss(c, rounded, addr);
                result = rounded;
            }
            return result;
        }
        /* Float to int conversion: emit via IR for correct sequencing */
        if (c->expr.is_float) {
            /* _Bool compares against zero; integer truncation is not
             * equivalent (for example, (_Bool)0.5 is true). */
            if (cast_ti && cast_ti->kind == TYPE_KIND_BOOL) {
                int b = lower_bool_from_double(c, result);
                c->expr.is_float = 0;
                return b;
            }
            if (cast_ti && cast_ti->kind == TYPE_KIND_INT128)
                return zc_emit_fp_to_i128(c, result,
                    (cast_ti->modifiers & TYPE_MOD_UNSIGNED) != 0);
            bool is_u64 = cast_ti && type_size(cast_ti) == 8 &&
                          (cast_ti->modifiers & TYPE_MOD_UNSIGNED) != 0;
            if (is_u64 && !zc_target_is_32bit(c)) {
                double two63 = 9223372036854775808.0;
                size_t ro63 = c->out.rodata_section.length;
                zero_cc_buf_put_bytes(&c->out.rodata_section, &two63, sizeof(double));
                int two63_f = zc_alloc_temp(c);
                ir_emit_fmov_imm(c, (uint32_t)two63_f, (int64_t)ro63);

                int cond_ge = zc_alloc_temp(c);
                ir_emit_cmp(c, result, two63_f);
                ir_emit_cond_set(c, cond_ge, CC_GE);

                int sub_f = zc_alloc_temp(c);
                ir_emit_fsub(c, (uint32_t)sub_f, (uint32_t)result, (uint32_t)two63_f);

                int hi_i = zc_alloc_temp(c);
                ir_emit_cvttsd2si(c, (uint32_t)hi_i, (uint32_t)sub_f);

                int bit63 = zc_alloc_temp(c);
                ir_emit_mov_imm(c, bit63, (int64_t)0x8000000000000000ULL);
                int hi_adj = zc_alloc_temp(c);
                ir_emit_xor(c, hi_adj, hi_i, bit63);

                int lo_i = zc_alloc_temp(c);
                ir_emit_cvttsd2si(c, (uint32_t)lo_i, (uint32_t)result);

                uint16_t label_lo = c->ir.next_label++;
                uint16_t label_done = c->ir.next_label++;
                ir_emit_cmp_zero(c, cond_ge);
                ir_emit_je(c, (uint32_t)cond_ge, label_lo);

                int int_res_temp = zc_alloc_temp(c);
                ir_emit_mov_reg(c, int_res_temp, hi_adj);
                ir_emit_jmp(c, label_done);

                ir_emit_label(c, label_lo);
                ir_emit_mov_reg(c, int_res_temp, lo_i);

                ir_emit_label(c, label_done);
                c->expr.is_float = 0;
                return int_res_temp;
            }
            int int_res_temp = zc_alloc_temp(c);
            /* Out-of-range float -> int: clamp to the target's range
             * (GCC -fno-trapping-math semantics; C99 6.3.1.4 leaves it
             * undefined): (int)2147483648.0f must be INT_MAX,
             * (unsigned)(-1.0) must be 0. Two FP compares and
             * conditional FP replaces keep the value in the FP model. */
            if (cast_ti) {
                size_t w = type_size(cast_ti);
                bool uns = (cast_ti->modifiers & TYPE_MOD_UNSIGNED) != 0;
                if (w == 1 || w == 2 || w == 4 || w == 8) {
                    double upper_b, lower_b, upper_c, lower_c;
                    if (uns) {
                        upper_b = (w == 1) ? 256.0 : (w == 2) ? 65536.0 : (w == 4) ? 4294967296.0 : 18446744073709551616.0;
                        upper_c = (w == 1) ? 255.0 : (w == 2) ? 65535.0 : (w == 4) ? 4294967295.0 : 18446744073709551615.0;
                        lower_b = 0.0;
                        lower_c = 0.0;
                    } else {
                        upper_b = (w == 1) ? 128.0 : (w == 2) ? 32768.0 : (w == 4) ? 2147483648.0 : 9223372036854775808.0;
                        upper_c = (w == 1) ? 127.0 : (w == 2) ? 32767.0 : (w == 4) ? 2147483647.0 : 9223372036854775807.0;
                        lower_b = (w == 1) ? -128.0 : (w == 2) ? -32768.0 : (w == 4) ? -2147483648.0 : -9223372036854775808.0;
                        lower_c = (w == 1) ? -128.0 : (w == 2) ? -32768.0 : (w == 4) ? -2147483648.0 : -9223372036854775808.0;
                    }
                    int n_bounds = (w == 8) ? 1 : 2;
                    double bnd[2] = { upper_b, lower_b };
                    double clp[2] = { upper_c, lower_c };
                    size_t pad = (8 - (c->out.rodata_section.length % 8)) % 8;
                    if (pad) { uint8_t z8[8] = {0}; zero_cc_buf_put_bytes(&c->out.rodata_section, z8, pad); }
                    size_t ro = c->out.rodata_section.length;
                    for (int k = 0; k < n_bounds; k++) {
                        zero_cc_buf_put_bytes(&c->out.rodata_section, &bnd[k], sizeof(double));
                        zero_cc_buf_put_bytes(&c->out.rodata_section, &clp[k], sizeof(double));
                    }
                    for (int k = 0; k < n_bounds; k++) {
                        int bt = zc_alloc_temp(c);
                        ir_emit_fmov_imm(c, (uint32_t)bt, (int64_t)(ro + 16 * k));
                        int ct = zc_alloc_temp(c);
                        ir_emit_cmp(c, result, bt);
                        ir_emit_cond_set(c, ct, k == 0 ? CC_GE : CC_LT);
                        uint16_t skip = c->ir.next_label++;
                        ir_emit_je(c, (uint32_t)ct, skip);
                        int cv = zc_alloc_temp(c);
                        ir_emit_fmov_imm(c, (uint32_t)cv, (int64_t)(ro + 16 * k + 8));
                        ir_emit_fmov(c, (uint32_t)result, (uint32_t)cv);
                        ir_emit_label(c, skip);
                    }
                }
            }
            if (zc_target_is_32bit(c) && cast_ti && type_size(cast_ti) == 8) {
                return zc_wide32_fp_to_i64(c, result);
            }
            if (zc_target_is_32bit(c) && cast_ti && type_size(cast_ti) == 4 &&
                (cast_ti->modifiers & TYPE_MOD_UNSIGNED) != 0) {
                int u32 = zc_wide32_fp_to_u32(c, result);
                ir_emit_mov_reg(c, int_res_temp, u32);
            } else {
                ir_emit_cvttsd2si(c, (uint32_t)int_res_temp, (uint32_t)result);
            }
            c->expr.is_float = 0;
            /* cvttsd2si yields a 64-bit int; extend to the cast target
             * width when it is a narrow int ((int)d, (short)d). */
            if (cast_ti) {
                size_t f2isz = type_size(cast_ti);
                if (f2isz == 1 || f2isz == 2 || f2isz == 4) {
                    bool f2isu = (cast_ti->modifiers & TYPE_MOD_UNSIGNED) != 0;
                    if (f2isu) ir_emit_zext(c, int_res_temp, (int)f2isz);
                    else ir_emit_sext(c, int_res_temp, (int)f2isz);
                }
            }
            return int_res_temp;
        }
        /* Vector->vector cast: same-size bit reinterpret (GCC allows
         * casts between vectors of different element types, e.g.
         * `(vector float)(vector int)x`). The source lowers to the
         * address of the vector object; copy its raw bytes into a
         * fresh temp object of the target vector type. */
        if (cast_ti && type_is_vector(cast_ti)) {
            ZeroCCASTNode *cs = zero_cc_ast_get(arena, node->left);
            TypeInfo *cst = cs ? ast_node_get_typeinfo(c, cs) : NULL;
            if (cst && type_is_vector(cst)) {
            size_t ctsz = type_size(cast_ti);
            if (ctsz >= 1 && ctsz <= 128) {
                c->loc.stack_frame = (c->loc.stack_frame + (int32_t)ctsz + 7) & ~7;
                int32_t vres_off = c->loc.stack_frame;
                int saddr = result; /* source vector in address form */
                for (size_t off = 0; off < ctsz; off += 8) {
                    size_t rem = ctsz - off;
                    int ca = zc_alloc_temp(c);
                    if (off == 0) { ir_emit_mov_reg(c, ca, saddr); }
                    else {
                        int o = zc_alloc_temp(c);
                        ir_emit_mov_imm(c, o, (int32_t)off);
                        ir_emit_add(c, ca, saddr, o);
                    }
                    int cv = zc_alloc_temp(c);
                    if (rem >= 8) ir_emit_deref(c, cv, ca);
                    else if (rem >= 4) ir_emit_load_32(c, cv, ca);
                    else if (rem >= 2) ir_emit_load_16(c, cv, ca);
                    else ir_emit_load_byte(c, cv, ca);
                    int da = zc_alloc_temp(c);
                    if (off == 0) { ir_emit_lea(c, da, BE(c)->fp_reg, -vres_off); }
                    else { ir_emit_lea(c, da, BE(c)->fp_reg, -(int32_t)(vres_off - (int32_t)off)); }
                    if (rem >= 8) ir_emit_store_64(c, cv, da);
                    else if (rem >= 4) ir_emit_store_32(c, cv, da);
                    else if (rem >= 2) ir_emit_store_16(c, cv, da);
                    else ir_emit_store_byte(c, cv, da);
                }
                int vaddr = zc_alloc_temp(c);
                ir_emit_lea(c, vaddr, BE(c)->fp_reg, -vres_off);
                c->expr.is_float = 0;
                return vaddr;
            }
            }
        }
        /* int->int narrowing cast ((int)longv, (short)x): extend the
         * 64-bit value to the target width so it carries true N-bit
         * semantics (a plain cast previously did nothing). The
         * truncation must go to a FRESH temp - in-place zext would
         * destroy a source operand that is used again after the cast
         * (`if (((int)x | (int)y) != 0) ...; return x + y;` -
         * c-torture execute/pr59014-2). */
        if (cast_ti) {
            size_t ctsz = type_size(cast_ti);
            /* (_Bool) of an __int128 tests all 128 bits, not the low word. */
            if (c->expr.is_128 && cast_ti->kind == TYPE_KIND_BOOL)
                return zc_i128_truth(c, result);
            if (c->expr.is_128 && (ctsz <= 8 && cast_ti->kind != TYPE_KIND_INT128)) {
                if (zc_target_is_32bit(c)) {
                    result = zc_w32_i128_trunc64(c, result);
                } else {
                    int trunc_t = zc_alloc_temp(c);
                    ir_emit_trunc128_64(c, trunc_t, result);
                    result = trunc_t;
                    c->expr.is_128 = 0;
                }
            }
            if (zc_target_is_32bit(c) && c->expr.is_64 && ctsz <= 4) {
                int trunc_t = zc_alloc_temp(c);
                ir_emit_trunc64_32(c, trunc_t, result);
                result = trunc_t;
                c->expr.is_64 = 0;
            }
            if (ctsz == 1 && cast_ti->kind == TYPE_KIND_BOOL) {
                /* int -> _Bool: normalize to 0/1, not the low byte. Fresh
                 * temp, same as the other narrowing casts. */
                int cast_t = zc_alloc_temp(c);
                ir_emit_mov_reg(c, cast_t, result);
                lower_bool_normalize(c, cast_t);
                result = cast_t;
            } else if (ctsz == 1 || ctsz == 2 || ctsz == 4) {
                bool ctsu = (cast_ti->modifiers & TYPE_MOD_UNSIGNED) != 0;
                int cast_t = zc_alloc_temp(c);
                ir_emit_mov_reg(c, cast_t, result);
                if (ctsu) ir_emit_zext(c, cast_t, (int)ctsz);
                else ir_emit_sext(c, cast_t, (int)ctsz);
                result = cast_t;
            } else if (zc_target_is_32bit(c) && ctsz == 8 && !c->expr.is_64 && !c->expr.is_float) {
                int src_u = 0;
                zero_cc_expr_int_info(c, arena, node->left, &src_u);
                int cast_t = zc_alloc_temp(c);
                if (src_u) ir_emit_zext32_64(c, cast_t, result);
                else       ir_emit_sext32_64(c, cast_t, result);
                result = cast_t;
                c->expr.is_64 = 1;
            } else if (ctsz == 16 && cast_ti->kind == TYPE_KIND_INT128 &&
                       !c->expr.is_128) {
                /* Sprint 113: int -> __int128 cast: widen the 64-bit value
                 * to a real GPR128 (lo,hi). Without this the 64-bit temp is
                 * consumed as a 128-bit pair whose hi register holds garbage
                 * (`(~((__uint128_t)0))` read random hi bits). The extension
                 * kind follows the SOURCE's signedness (C 6.3.1.3), not the
                 * cast target's: `(__int128)<unsigned long with top bit set>`
                 * zero-extends (fuzz seed 20261137, test/jit/
                 * int128_unsigned_widen.c). */
                int src_u = 0;
                zero_cc_expr_int_info(c, arena, node->left, &src_u);
                if (zc_target_is_32bit(c)) {
                    result = zc_w32_i128_from_scalar(c, result, c->expr.is_64 != 0, src_u != 0);
                } else {
                    int cast_t = zc_alloc_temp(c);
                    if (src_u) ir_emit_zext64_128(c, cast_t, result);
                    else ir_emit_sext64_128(c, cast_t, result);
                    result = cast_t;
                    c->expr.is_128 = 1;
                }
            }
        }
        return result;
}

/* Integer local initialization stores the converted value. Test both
 * limbs for wide inputs before reducing to the byte-sized bool. */
int lower_local_init_value(ZeroCCCompiler *c, int src,
                           const ZeroCCType *type, int is128) {
    if (type->tag != TYPE_BOOL) return src;
    if (is128) return zc_i128_truth(c, src);
    int val = zc_alloc_temp(c);
    if (zc_target_is_32bit(c) && c->expr.is_64) {
        int lo = zc_alloc_temp(c), hi = zc_alloc_temp(c);
        ir_emit_trunc64_32(c, lo, src);
        ir_emit_hi64(c, hi, src);
        ir_emit_or(c, val, lo, hi);
    } else {
        ir_emit_mov_reg(c, val, src);
    }
    lower_bool_normalize(c, val);
    c->expr.is_64 = 0;
    c->expr.is_128 = 0;
    return val;
}
