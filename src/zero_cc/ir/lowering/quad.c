/* Scalar binary128 objects, target call placement, and TFmode helpers. */
#include "zero_cc/isa/riscv/riscv32_softfp.h"
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/abi_value_layout.h"
#include "zero_cc/ir/lowering/x87_ext80_complex.h"

/* ---------------------------------------------------------------------
 * Quad values are addresses of 16-byte IEEE binary128 objects. Software
 * operations call zero_rt helpers with the target's scalar calling convention.
 * x86-64 uses one XMM register and an FP spill-slot record per argument;
 * AArch64 uses a vector register. RV64 uses GPR pairs and RV32 passes objects
 * by reference, with a caller-provided result slot for a quad return.
 * Object copies use RV32 word transfers rather than a 128-bit register pair.
 * ------------------------------------------------------------------- */

int zc_f128_new_obj(ZeroCCCompiler *c) {
    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
    c->loc.stack_frame += 16;
    int32_t off = c->loc.stack_frame;
    int addr = zc_alloc_temp(c);
    ir_emit_lea(c, (uint32_t)addr, BE(c)->fp_reg, -off);
    return addr;
}

int zc_f128_half(ZeroCCCompiler *c, int obj_addr, int hi) {
    if (!hi) {
        int lo = zc_alloc_temp(c);
        ir_emit_deref(c, lo, obj_addr);
        return lo;
    }
    int o8 = zc_alloc_temp(c);
    ir_emit_mov_imm(c, o8, 8);
    int a8 = zc_alloc_temp(c);
    ir_emit_add(c, a8, obj_addr, o8);
    int hv = zc_alloc_temp(c);
    ir_emit_deref(c, hv, a8);
    return hv;
}

static int zc_f128_word_at(ZeroCCCompiler *c, int obj_addr, int offset) {
    if (!offset) return obj_addr;
    int disp = zc_alloc_temp(c);
    int addr = zc_alloc_temp(c);
    ir_emit_mov_imm(c, disp, offset);
    ir_emit_add(c, addr, obj_addr, disp);
    return addr;
}

int zc_f128_high_word(ZeroCCCompiler *c, int obj_addr) {
    int value = zc_alloc_temp(c);
    int addr = zc_f128_word_at(c, obj_addr, zc_rv32_scalar_quad(c) ? 12 : 8);
    ir_emit_deref(c, value, addr);
    return value;
}

void zc_f128_store_high_word(ZeroCCCompiler *c, int obj_addr, int high_word) {
    bool ilp32 = zc_rv32_scalar_quad(c);
    int addr = zc_f128_word_at(c, obj_addr, ilp32 ? 12 : 8);
    if (ilp32) ir_emit_store_32(c, high_word, addr);
    else ir_emit_store_64(c, high_word, addr);
}

int zc_f128_significand_bits(ZeroCCCompiler *c, int obj_addr, int high_word) {
    bool ilp32 = zc_rv32_scalar_quad(c);
    int value = zc_alloc_temp(c);
    int mask = zc_alloc_temp(c);
    ir_emit_mov_imm(c, mask, ilp32 ? 0xFFFF : INT64_C(0x0000FFFFFFFFFFFF));
    ir_emit_and(c, value, high_word, mask);
    for (int off = 0; off < (ilp32 ? 12 : 8); off += ilp32 ? 4 : 8) {
        int word = zc_alloc_temp(c);
        int addr = zc_f128_word_at(c, obj_addr, off);
        ir_emit_deref(c, word, addr);
        ir_emit_or(c, value, value, word);
    }
    return value;
}

/* Copy nq quad argument objects into fresh 16-byte frame slots (one
 * ZC_FPSLOT_V128 side-table entry each) and produce a vload arg temp
 * per argument. Fills args_out[]/slots_out[]. */
void zc_spill_fp_quad_slots(ZeroCCCompiler *c, const int *addrs, int nq,
                                int *args_out, int32_t *slots_out) {
    for (int h = 0; h < nq; h++) {
        c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
        c->loc.stack_frame += 16;
        int32_t slot = c->loc.stack_frame;
        for (int vw = 0; vw < 2; vw++) {
            int half = zc_f128_half(c, addrs[h], vw);
            ir_emit_store(c, (uint32_t)half, BE(c)->fp_reg, -(slot - 8 * vw));
        }
        slots_out[h] = slot | (ZC_FPSLOT_V128 << 24);
        args_out[h] = zc_alloc_temp(c);
        ir_emit_vload(c, (uint32_t)args_out[h], (uint32_t)addrs[h]);
    }
}

/* Marshal a RV64 TFmode helper's quad arguments into a0-a3. */
static void zc_rv64_f128_call(ZeroCCCompiler *c, const char *fn, int a, int b) {
    int a_lo = zc_f128_half(c, a, 0);
    int a_hi = zc_f128_half(c, a, 1);
    int b_lo = b == (int)TEMP_NONE ? b : zc_f128_half(c, b, 0);
    int b_hi = b == (int)TEMP_NONE ? b : zc_f128_half(c, b, 1);
    ir_emit_call(c, fn);
    zc_patch_fp_helper_call(c, b == (int)TEMP_NONE ? 2 : 4, a_lo, a_hi, 0, 0);
    if (b != (int)TEMP_NONE) {
        ir_emit_call_arg(c, b_lo, 0, 255);
        ir_emit_call_arg(c, b_hi, 0, 255);
    }
}

/* Materialize the psABI return value into an address-form quad. */
int zc_f128_collect_result(ZeroCCCompiler *c) {
    if (zc_rv64_scalar_quad(c)) {
        int lo = zc_alloc_temp(c);
        int hi = zc_alloc_temp(c);
        ir_emit_mov_reg(c, lo, VREG_0);
        ir_emit_mov_reg(c, hi, VREG_2);
        c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 16;
        int32_t off = c->loc.stack_frame;
        ir_emit_store(c, lo, BE(c)->fp_reg, -off);
        ir_emit_store(c, hi, BE(c)->fp_reg, -off + 8);
        int obj = zc_alloc_temp(c);
        ir_emit_lea(c, obj, BE(c)->fp_reg, -off);
        return obj;
    }
    int obj = zc_f128_new_obj(c);
    ir_emit_vstore(c, (uint32_t)obj, (uint32_t)VREG_F0);
    return obj;
}

void zc_f128_place_result(ZeroCCCompiler *c, int addr) {
    if (zc_rv64_scalar_quad(c)) {
        int lo = zc_f128_half(c, addr, 0);
        int hi = zc_f128_half(c, addr, 1);
        ir_emit_mov_reg(c, VREG_0, lo);
        ir_emit_mov_reg(c, VREG_2, hi);
    } else {
        ir_emit_vload(c, VREG_F0, addr);
    }
}

int zc_emit_f128_const(ZeroCCCompiler *c, uint64_t lo, uint64_t hi) {
    while (c->out.rodata_section.length % 16 != 0) zero_cc_emit_u8(&c->out.rodata_section, 0);
    size_t ro = c->out.rodata_section.length;
    zero_cc_buf_put_bytes(&c->out.rodata_section, &lo, sizeof(lo));
    zero_cc_buf_put_bytes(&c->out.rodata_section, &hi, sizeof(hi));
    int addr = zc_alloc_temp(c);
    ir_emit_lea_rip(c, (uint32_t)addr, ro);
    return addr;
}

void zc_copy_quad_obj(ZeroCCCompiler *c, int src_addr, int dst_addr) {
    if (zc_rv32_scalar_quad(c)) {
        zc_emit_mem_copy(c, src_addr, dst_addr, 16);
    } else {
        int t = zc_alloc_temp(c);
        ir_emit_load128(c, t, src_addr);
        ir_emit_store128(c, t, dst_addr);
    }
}

void zc_init_rv_quad_complex(ZeroCCCompiler *c, int dst, int real) {
    zc_copy_quad_obj(c, real, dst);
    int imag = zc_f128_word_at(c, dst, 16);
    zc_copy_quad_obj(c, zc_emit_f128_const(c, 0, 0), imag);
}

int zc_new_rv_quad_complex(ZeroCCCompiler *c, int real) {
    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 32;
    int dst = zc_alloc_temp(c);
    ir_emit_lea(c, dst, BE(c)->fp_reg, -c->loc.stack_frame);
    zc_init_rv_quad_complex(c, dst, real);
    return dst;
}

void zc_store_rv_cx_arg(ZeroCCCompiler *c, int dst, int value,
                        const TypeInfo *type, bool is_complex, size_t part_bytes) {
    if (!is_complex) {
        zc_init_rv_quad_complex(c, dst, zc_f128_convert_temp(c, value, type));
        return;
    }
    const TypeInfo *part = type && type->kind == TYPE_KIND_COMPLEX ? type->details.array.base : NULL;
    bool floating = !part || zc_cx_elem_fp_ti(part);
    if (floating && part_bytes == 16) {
        zc_emit_mem_copy(c, value, dst, 32);
        return;
    }
    for (int i = 0; i < 2; i++) {
        int src = zc_f128_word_at(c, value, i * (int)part_bytes);
        int dest = zc_f128_word_at(c, dst, i * 16);
        if (floating) {
            int v = zc_cx_load_fp_part(c, src, part_bytes, zc_cx_elem_half_ti(part));
            zc_cx_store_fp_part(c, dest, v, 16, 0);
        } else {
            int v = zc_alloc_temp(c);
            c->expr.is_float = 0;
            c->expr.is_64 = zc_rv32_scalar_quad(c) && part_bytes == 8;
            if (part_bytes == 1) ir_emit_load_byte(c, v, src);
            else if (part_bytes == 2) ir_emit_load_16(c, v, src);
            else if (part_bytes == 4) ir_emit_load_32(c, v, src);
            else if (c->expr.is_64) ir_emit_load64(c, v, src, 0);
            else ir_emit_deref(c, v, src);
            if (part_bytes < 8) lower_extend_narrow(c, v, part);
            zc_copy_quad_obj(c, zc_f128_convert_temp(c, v, part), dest);
        }
    }
}

int zc_emit_f128_copy(ZeroCCCompiler *c, int src_addr) {
    int obj = zc_f128_new_obj(c);
    zc_copy_quad_obj(c, src_addr, obj);
    return obj;
}

int zc_emit_f128_binop(ZeroCCCompiler *c, const char *fn, int a_addr, int b_addr) {
    zc_register_fp_helper(c, fn);
    if (zc_rv32_scalar_quad(c)) {
        int obj = zc_f128_new_obj(c);
        ir_emit_call(c, fn);
        zc_patch_fp_helper_call(c, 3, obj, a_addr, 0, 0);
        ir_emit_call_arg(c, b_addr, 0, 255);
        return obj;
    }
    if (zc_rv64_scalar_quad(c)) {
        zc_rv64_f128_call(c, fn, a_addr, b_addr);
        return zc_f128_collect_result(c);
    }
    int addrs[2] = { a_addr, b_addr };
    int args[2];
    int32_t slots[2];
    zc_spill_fp_quad_slots(c, addrs, 2, args, slots);
    ir_emit_call(c, fn);
    zc_patch_fp_helper_call(c, 2, args[0], args[1], 1, 2);
    zc_emit_fp_helper_slots(c, slots, 2);
    return zc_f128_collect_result(c);
}

int zc_emit_f128_cmp_call(ZeroCCCompiler *c, const char *fn, int a_addr, int b_addr) {
    zc_register_fp_helper(c, fn);
    if (zc_rv32_scalar_quad(c)) {
        ir_emit_call(c, fn);
        zc_patch_fp_helper_call(c, 2, a_addr, b_addr, 0, 0);
    } else if (zc_rv64_scalar_quad(c)) {
        zc_rv64_f128_call(c, fn, a_addr, b_addr);
    } else {
        int addrs[2] = { a_addr, b_addr };
        int args[2];
        int32_t slots[2];
        zc_spill_fp_quad_slots(c, addrs, 2, args, slots);
        ir_emit_call(c, fn);
        zc_patch_fp_helper_call(c, 2, args[0], args[1], 1, 2);
        zc_emit_fp_helper_slots(c, slots, 2);
    }
    int res = zc_alloc_temp(c);
    ir_emit_mov_reg(c, (uint32_t)res, VREG_0);
    ir_emit_sext(c, res, 4);
    return res;
}

/* Call a tf helper taking ONE quad argument; the result handling is
 * the caller's (result collect or scalar move). */
static void zc_f128_call_1q(ZeroCCCompiler *c, const char *fn, int addr) {
    zc_register_fp_helper(c, fn);
    if (zc_rv32_scalar_quad(c)) {
        ir_emit_call(c, fn);
        zc_patch_fp_helper_call(c, 1, addr, TEMP_NONE, 0, 0);
        return;
    }
    if (zc_rv64_scalar_quad(c)) {
        zc_rv64_f128_call(c, fn, addr, TEMP_NONE);
        return;
    }
    int args[1];
    int32_t slots[1];
    zc_spill_fp_quad_slots(c, &addr, 1, args, slots);
    ir_emit_call(c, fn);
    zc_patch_fp_helper_call(c, 1, args[0], TEMP_NONE, 1, 1);
    zc_emit_fp_helper_slots(c, slots, 1);
}

/* RV32 soft float: float and double helper arguments and results are the
 * raw bits in integer registers, moved through an 8-byte frame slot. */
static int zc_soft_bits_slot(ZeroCCCompiler *c, int32_t *slot) {
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    *slot = c->loc.stack_frame;
    int sa = zc_alloc_temp(c);
    ir_emit_lea(c, (uint32_t)sa, BE(c)->fp_reg, -*slot);
    return sa;
}

/* Call fn(quad *result, bits) with the slot's low `words` words. */
static int zc_soft_extend_call(ZeroCCCompiler *c, const char *fn, int sa, int words) {
    int bits = zc_alloc_temp(c);
    int lo = bits;
    int hi = TEMP_NONE;
    if (words == 2) {
        ir_emit_load64(c, bits, sa, 0);
        lo = zc_alloc_temp(c);
        hi = zc_alloc_temp(c);
        ir_emit_trunc64_32(c, lo, bits);
        ir_emit_hi64(c, hi, bits);
    } else {
        ir_emit_deref(c, bits, sa);
    }
    int obj = zc_f128_new_obj(c);
    ir_emit_call(c, fn);
    zc_patch_fp_helper_call(c, words == 2 ? 3 : 2, obj, lo, 0, 0);
    if (words == 2) ir_emit_call_arg(c, hi, 0, 255);
    return obj;
}

/* RV32 soft float: __divdc3(double ar, ai, br, bi) as ilp32 passes it, nine
 * words: the result pointer, a1-a7, and the last word on the stack. Returns
 * the address of the {real, imag} result. */
int zc_soft_divdc3(ZeroCCCompiler *c, const int vals[4]) {
    int words[8];
    for (int i = 0; i < 4; i++) {
        int32_t slot;
        int sa = zc_soft_bits_slot(c, &slot);
        ir_emit_fstore(c, (uint32_t)vals[i], TEMP_NONE, -slot);
        int bits = zc_alloc_temp(c);
        ir_emit_load64(c, bits, sa, 0);
        words[2 * i] = zc_alloc_temp(c);
        words[2 * i + 1] = zc_alloc_temp(c);
        ir_emit_trunc64_32(c, words[2 * i], bits);
        ir_emit_hi64(c, words[2 * i + 1], bits);
    }
    int obj = zc_f128_new_obj(c);
    ir_emit_call(c, "__divdc3");
    zc_patch_fp_helper_call(c, 9, obj, words[0], 0, 0);
    for (int i = 1; i < 8; i++)
        ir_emit_call_arg(c, (uint32_t)words[i], 0, i < 7 ? 255 : 0);
    return obj;
}

void zc_soft_divdc3_parts(ZeroCCCompiler *c, const int vals[4], int out_r, int out_i) {
    int q = zc_soft_divdc3(c, vals), o8 = zc_alloc_temp(c), qi = zc_alloc_temp(c);
    ir_emit_mov_imm(c, o8, 8);
    ir_emit_add(c, qi, q, o8);
    ir_emit_vloadsd(c, (uint32_t)out_r, (uint32_t)q);
    ir_emit_vloadsd(c, (uint32_t)out_i, (uint32_t)qi);
}

int zc_emit_f128_to_double(ZeroCCCompiler *c, int addr) {
    zc_f128_call_1q(c, "__trunctfdf2", addr);
    if (zc_rv32_softfp(c)) {
        int lo = zc_alloc_temp(c);
        ir_emit_mov_reg(c, (uint32_t)lo, VREG_0);
        int hi = zc_alloc_temp(c);
        ir_emit_mov_reg(c, hi, zc_scalar_i64_result_reg(1));
        int bits = zc_alloc_temp(c);
        ir_emit_mk64(c, bits, lo, hi);
        int32_t slot;
        int sa = zc_soft_bits_slot(c, &slot);
        ir_emit_store64(c, bits, sa, 0);
        int res = zc_alloc_temp(c);
        ir_emit_fload(c, (uint32_t)res, TEMP_NONE, -slot);
        return res;
    }
    int res = zc_alloc_temp(c);
    ir_emit_fmov(c, (uint32_t)res, (uint32_t)VREG_F0);
    return res;
}

int zc_emit_f128_to_float(ZeroCCCompiler *c, int addr) {
    zc_f128_call_1q(c, "__trunctfsf2", addr);
    if (zc_rv32_softfp(c)) {
        int bits = zc_alloc_temp(c);
        ir_emit_mov_reg(c, (uint32_t)bits, VREG_0);
        int32_t slot;
        int sa = zc_soft_bits_slot(c, &slot);
        ir_emit_store(c, (uint32_t)bits, BE(c)->fp_reg, -slot);
        int res = zc_alloc_temp(c);
        ir_emit_vloadss(c, (uint32_t)res, (uint32_t)sa);
        return res;
    }
    /* The float result rides in the low 32 bits of VREG_F0 as a raw
     * ABI float pattern; capture it with the RAW store (vstoress
     * would reinterpret VREG_F0 as a model double and narrow that -
     * with a libgcc-convention helper the "double" is a subnormal
     * ~0), then reload as the model double (vloadss). */
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t slot = c->loc.stack_frame;
    int sa = zc_alloc_temp(c);
    ir_emit_lea(c, (uint32_t)sa, BE(c)->fp_reg, -slot);
    ir_emit_vstoress_raw(c, (uint32_t)sa, (uint32_t)VREG_F0);
    int res = zc_alloc_temp(c);
    ir_emit_vloadss(c, (uint32_t)res, (uint32_t)sa);
    return res;
}

int zc_emit_f128_to_int(ZeroCCCompiler *c, int addr, const TypeInfo *dst_ti) {
    size_t dsz = dst_ti ? type_size(dst_ti) : 8;
    bool uns = dst_ti && (dst_ti->modifiers & TYPE_MOD_UNSIGNED);
    return zc_emit_f128_to_int_sz(c, addr, dsz, uns);
}

int zc_emit_f128_to_int_sz(ZeroCCCompiler *c, int addr, size_t dsz, bool uns) {
    const char *fn = (dsz >= 8) ? (uns ? "__fixunstfdi" : "__fixtfdi")
                                : (uns ? "__fixunstfsi" : "__fixtfsi");
    zc_f128_call_1q(c, fn, addr);
    int res = zc_alloc_temp(c);
    ir_emit_mov_reg(c, (uint32_t)res, VREG_0);
    if (zc_rv32_scalar_quad(c) && dsz >= 8) {
        int hi = zc_alloc_temp(c);
        ir_emit_mov_reg(c, hi, zc_scalar_i64_result_reg(1));
        int wide = zc_alloc_temp(c);
        ir_emit_mk64(c, wide, res, hi);
        c->expr.is_64 = 1;
        return wide;
    }
    if (dsz < 8) {
        /* si-family results are 32-bit; extend to the temp's full width
         * the way the destination type reads it, then narrow for
         * 1/2-byte destinations. */
        if (uns) ir_emit_zext(c, (uint32_t)res, 4);
        else ir_emit_sext(c, (uint32_t)res, 4);
        if (dsz == 1 || dsz == 2) {
            if (uns) ir_emit_zext(c, (uint32_t)res, (int)dsz);
            else ir_emit_sext(c, (uint32_t)res, (int)dsz);
        }
    }
    return res;
}

int zc_emit_f128_to_bool(ZeroCCCompiler *c, int addr) {
    if (zc_rv32_scalar_quad(c)) {
        int zero = zc_emit_f128_const(c, 0, 0);
        int rel = zc_emit_f128_cmp_call(c, "__netf2", addr, zero);
        lower_bool_normalize(c, rel);
        return rel;
    }
    /* Exact without a call: nonzero iff any significand/exponent bit
     * is set (the sign bit alone is -0.0, which is false). */
    int lo = zc_f128_half(c, addr, 0);
    int hi = zc_f128_half(c, addr, 1);
    int m = zc_alloc_temp(c);
    ir_emit_mov_imm(c, m, (int64_t)0x7FFFFFFFFFFFFFFFULL);
    int hm = zc_alloc_temp(c);
    ir_emit_and(c, (uint32_t)hm, (uint32_t)hi, (uint32_t)m);
    int t = zc_alloc_temp(c);
    ir_emit_or(c, (uint32_t)t, (uint32_t)lo, (uint32_t)hm);
    int z = zc_alloc_temp(c);
    ir_emit_mov_imm(c, z, 0);
    int res = zc_alloc_temp(c);
    ir_emit_cmp(c, (uint32_t)t, (uint32_t)z);
    ir_emit_cond_set(c, (uint32_t)res, CC_NE);
    return res;
}

int zc_emit_f128_from_double(ZeroCCCompiler *c, int fp_temp) {
    zc_register_fp_helper(c, "__extenddftf2");
    if (zc_rv32_softfp(c)) {
        int32_t slot;
        int sa = zc_soft_bits_slot(c, &slot);
        ir_emit_fstore(c, (uint32_t)fp_temp, TEMP_NONE, -slot);
        return zc_soft_extend_call(c, "__extenddftf2", sa, 2);
    }
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t slot = c->loc.stack_frame;
    ir_emit_fstore(c, (uint32_t)fp_temp, TEMP_NONE, -slot);
    int arg = zc_alloc_temp(c);
    ir_emit_fload(c, (uint32_t)arg, TEMP_NONE, -slot);
    if (zc_rv32_scalar_quad(c)) {
        int obj = zc_f128_new_obj(c);
        ir_emit_call(c, "__extenddftf2");
        zc_patch_fp_helper_call(c, 2, obj, arg, 1, 1);
        ((Instr *)&ir_get_buffer(c)[ir_get_count(c) - 1])->cond = 0;
        int32_t dslot = slot | (ZC_FPSLOT_F64 << 24);
        zc_emit_fp_helper_slots(c, &dslot, 1);
        return obj;
    }
    ir_emit_call(c, "__extenddftf2");
    zc_patch_fp_helper_call(c, 1, arg, TEMP_NONE, 1, 1);
    int32_t slots[1] = { slot };
    zc_emit_fp_helper_slots(c, slots, 1);
    return zc_f128_collect_result(c);
}

int zc_emit_f128_from_float(ZeroCCCompiler *c, int fp_temp) {
    zc_register_fp_helper(c, "__extendsftf2");
    /* The helper takes a float: the spill slot must hold the float bit
     * pattern in its low 4 bytes (high half zeroed). */
    if (zc_rv32_softfp(c)) {
        int32_t s;
        int addr = zc_soft_bits_slot(c, &s);
        int zero = zc_alloc_temp(c);
        ir_emit_mov_imm(c, zero, 0);
        ir_emit_store(c, (uint32_t)zero, BE(c)->fp_reg, -s);
        ir_emit_vstoress(c, (uint32_t)addr, (uint32_t)fp_temp);
        return zc_soft_extend_call(c, "__extendsftf2", addr, 1);
    }
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t slot = c->loc.stack_frame;
    int z = zc_alloc_temp(c);
    ir_emit_mov_imm(c, z, 0);
    ir_emit_store(c, (uint32_t)z, BE(c)->fp_reg, -slot);
    int sa = zc_alloc_temp(c);
    ir_emit_lea(c, (uint32_t)sa, BE(c)->fp_reg, -slot);
    ir_emit_vstoress(c, (uint32_t)sa, (uint32_t)fp_temp);
    int arg = zc_alloc_temp(c);
    ir_emit_fload(c, (uint32_t)arg, TEMP_NONE, -slot);
    if (zc_rv32_scalar_quad(c)) {
        int obj = zc_f128_new_obj(c);
        ir_emit_call(c, "__extendsftf2");
        zc_patch_fp_helper_call(c, 2, obj, arg, 1, 1);
        ((Instr *)&ir_get_buffer(c)[ir_get_count(c) - 1])->cond = 0;
        int32_t fslot = slot | (ZC_FPSLOT_F32 << 24);
        zc_emit_fp_helper_slots(c, &fslot, 1);
        return obj;
    }
    ir_emit_call(c, "__extendsftf2");
    zc_patch_fp_helper_call(c, 1, arg, TEMP_NONE, 1, 1);
    int32_t slots[1] = { slot };
    zc_emit_fp_helper_slots(c, slots, 1);
    return zc_f128_collect_result(c);
}

int zc_emit_f128_from_int(ZeroCCCompiler *c, int int_temp, const TypeInfo *src_ti) {
    size_t ssz = src_ti ? type_size(src_ti) : 8;
    bool uns = src_ti && (src_ti->modifiers & TYPE_MOD_UNSIGNED);
    const char *fn;
    int arg = int_temp;
    if (ssz >= 8) {
        fn = uns ? "__floatunditf" : "__floatditf";
    } else {
        fn = uns ? "__floatunsitf" : "__floatsitf";
        /* The helper reads a full 32-bit int; extend the value from
         * its true width first so stale high bits cannot leak in. */
        int ext = zc_alloc_temp(c);
        ir_emit_mov_reg(c, (uint32_t)ext, (uint32_t)int_temp);
        if (uns) ir_emit_zext(c, (uint32_t)ext, (int)ssz);
        else ir_emit_sext(c, (uint32_t)ext, (int)ssz);
        arg = ext;
    }
    zc_register_fp_helper(c, fn);
    if (zc_rv32_scalar_quad(c)) {
        int obj = zc_f128_new_obj(c);
        int lo = arg;
        int hi = TEMP_NONE;
        if (ssz >= 8) {
            lo = zc_alloc_temp(c);
            hi = zc_alloc_temp(c);
            ir_emit_trunc64_32(c, lo, arg);
            ir_emit_hi64(c, hi, arg);
        }
        ir_emit_call(c, fn);
        zc_patch_fp_helper_call(c, ssz >= 8 ? 3 : 2, obj, lo, 0, 0);
        if (ssz >= 8) ir_emit_call_arg(c, hi, 0, 255);
        return obj;
    }
    ir_emit_call(c, fn);
    zc_patch_fp_helper_call(c, 1, arg, TEMP_NONE, 0, 0);

    return zc_f128_collect_result(c);
}

int zc_f128_convert_temp(ZeroCCCompiler *c, int t, const TypeInfo *ti) {
    if (zc_ext80_exp_type(c, ti)) return zc_ext80_as_quad(c, t);
    if (zc_ti_is_quad(c, ti)) {
        c->expr.is_float = 0;
        return t;
    }
    if (ti && ti->kind == TYPE_KIND_COMPLEX && !c->expr.is_float &&
        zc_cx_f128_el_ti(c, ti->details.array.base)) {
        /* Complex -> scalar quad takes the real part (copied: the
         * result is a value, not an alias of the object's part). */
        c->expr.is_float = 0;
        return zc_emit_f128_copy(c, t);
    }
    if (zc_long_double_is_binary128(c) && ti && ti->kind == TYPE_KIND_COMPLEX) {
        const TypeInfo *part = ti->details.array.base;
        /* is_float: the caller already converted to the model double. */
        if (!c->expr.is_float && part && zc_ti_is_quad(c, part)) {
            c->expr.is_float = 0;
            return t; /* the real component is already a quad object */
        }
        if (!c->expr.is_float) t = zc_complex_to_scalar(c, t, ti, true, false, 8, false);
        c->expr.is_float = 1;
        ti = NULL;
    }
    if (c->expr.is_float) {
        int r = (ti && ti->kind == TYPE_KIND_FLOAT)
                    ? zc_emit_f128_from_float(c, t)
                    : zc_emit_f128_from_double(c, t);
        c->expr.is_float = 0;
        return r;
    }
    if (c->expr.is_128) {
        /* __int128 -> quad, composed exactly: hi * 2^64 + lo with the
         * signed high half and the unsigned low half. */
        int lo = zc_alloc_temp(c);
        ir_emit_lo128(c, (uint32_t)lo, (uint32_t)t);
        int hi = zc_alloc_temp(c);
        ir_emit_hi128(c, (uint32_t)hi, (uint32_t)t);
        TypeInfo s64 = {0}, u64 = {0};
        s64.kind = TYPE_KIND_LONG; u64.kind = TYPE_KIND_LONG;
        u64.modifiers = TYPE_MOD_UNSIGNED;
        int a = zc_emit_f128_from_int(c, hi, &s64);
        int scale = zc_emit_f128_const(c, 0, (uint64_t)0x403FULL << 48); /* 2^64 */
        a = zc_emit_f128_binop(c, "__multf3", a, scale);
        int b = zc_emit_f128_from_int(c, lo, &u64);
        int r = zc_emit_f128_binop(c, "__addtf3", a, b);
        c->expr.is_128 = 0;
        c->expr.is_float = 0;
        return r;
    }
    {
        int r = zc_emit_f128_from_int(c, t, ti);
        c->expr.is_float = 0;
        return r;
    }
}

/* Convert an address-form quad object to a NON-quad destination,
 * described by parts (kind is a TYPE_KIND_* value; the integer path
 * uses only dst_size/dst_unsigned). This is the implicit-conversion
 * counterpart of the explicit-cast dispatch in lowering/cast.c:
 * assignment, declaration initializers, returns and call arguments all
 * convert a quad source through here. Sets expr.is_float to the
 * result's form (1 for float/double/half/bf16 model values). */
int zc_f128_convert_from(ZeroCCCompiler *c, int addr, int dst_kind,
                         size_t dst_size, bool dst_unsigned,
                         bool dst_is_half, bool dst_is_bf16) {
    if (dst_is_half) {
        /* quad -> _Float16: through the exact double value, then the
         * single-rounding half conversion (mirrors the cast path). */
        int d = zc_emit_f128_to_double(c, addr);
        int hb = zc_alloc_temp(c);
        zc_emit_cvtd2h(c, (uint32_t)hb, (uint32_t)d);
        int hr = zc_alloc_temp(c);
        zc_emit_cvth2d(c, (uint32_t)hr, (uint32_t)hb);
        c->expr.is_float = 1;
        return hr;
    }
    if (dst_is_bf16) {
        int d = zc_emit_f128_to_double(c, addr);
        int hb = zc_alloc_temp(c);
        zc_emit_cvtd2bf(c, (uint32_t)hb, (uint32_t)d);
        int hr = zc_alloc_temp(c);
        zc_emit_cvtbf2d(c, (uint32_t)hr, (uint32_t)hb);
        c->expr.is_float = 1;
        return hr;
    }
    switch (dst_kind) {
        case TYPE_KIND_DOUBLE: {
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
            c->expr.is_float = 0;
            return addr;
        default: {
            int r = zc_emit_f128_to_int_sz(c, addr, dst_size, dst_unsigned);
            c->expr.is_float = 0;
            return r;
        }
    }
}

int zc_f128_convert_from_zt(ZeroCCCompiler *c, int addr, const ZeroCCType *dst) {
    int kind = TYPE_KIND_LONG;
    if (dst) {
        if (dst->tag == TYPE_FLOAT) kind = TYPE_KIND_FLOAT;
        else if (dst->tag == TYPE_DOUBLE) kind = TYPE_KIND_DOUBLE;
        else if (dst->tag == TYPE_BOOL) kind = TYPE_KIND_BOOL;
        else if (dst->tag == TYPE_VOID) kind = TYPE_KIND_VOID;
    }
    return zc_f128_convert_from(c, addr, kind,
                                dst ? dst->size : 8,
                                dst ? zero_cc_type_is_unsigned(dst) : false,
                                dst ? dst->is_half : false,
                                dst ? dst->is_bf16 : false);
}

int zc_f128_convert_from_ti(ZeroCCCompiler *c, int addr, const TypeInfo *dst) {
    return zc_f128_convert_from(c, addr,
                                dst ? dst->kind : TYPE_KIND_LONG,
                                dst ? type_size(dst) : 8,
                                dst ? (dst->modifiers & TYPE_MOD_UNSIGNED) != 0 : false,
                                dst ? dst->is_half : false,
                                dst ? dst->is_bf16 : false);
}

int zc_f128_lower_value(ZeroCCCompiler *c, ZeroCCASTArena *arena, ASTRef ref) {
    int t = lower_expr(c, arena, ref);
    ZeroCCASTNode *n = zero_cc_ast_get(arena, ref);
    TypeInfo *ti = n ? ast_node_get_typeinfo(c, n) : NULL;
    return zc_f128_convert_temp(c, t, ti);
}

void zc_rv64_spill_quad_arg(ZeroCCCompiler *c, int src, bool unnamed, int gp_cap,
                            int *gp, int *stack, int *idx, int32_t *off, uint8_t *pos) {
    ZcRv64QuadArg slots = zc_rv64_quad_arg(gp, stack, gp_cap, unnamed);
    for (int w = -slots.skipped_gp; w < 2 && *idx < IR_CALL_MAX_ARGS; w++) {
        int word;
        if (w < 0) {
            word = zc_alloc_temp(c);
            ir_emit_mov_imm(c, word, 0);
        } else {
            word = zc_f128_half(c, src, w);
        }
        pos[*idx] = w < slots.gp_words ? 255 : (uint8_t)(slots.stack_first + w - slots.gp_words);
        c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
        off[(*idx)++] = c->loc.stack_frame;
        ir_emit_store(c, word, BE(c)->fp_reg, -c->loc.stack_frame);
    }
}

/* ---- Sprint 1430: _Complex _Float128 on x86-64 ----
 * The object is two binary128 parts (32 bytes, align 16), real first.
 * Arithmetic is true binary128: each part operation is a tf helper call
 * on address-form part objects, never the double model the generic
 * complex paths load parts into. */
bool zc_cx_f128_el_ti(const ZeroCCCompiler *c, const TypeInfo *el) {
    return c && c->tgt.isa == ISA_X86_64 && el && el->is_float128;
}

bool zc_cx_f128_el_zt(const ZeroCCCompiler *c, const ZeroCCType *el) {
    return c && c->tgt.isa == ISA_X86_64 && el && el->is_float128;
}

int zc_cx_f128_part_addr(ZeroCCCompiler *c, int addr, int imag) {
    if (!imag) return addr;
    int off = zc_alloc_temp(c);
    ir_emit_mov_imm(c, off, 16);
    int part = zc_alloc_temp(c);
    ir_emit_add(c, part, addr, off);
    return part;
}

int zc_cx_f128_new_obj(ZeroCCCompiler *c) {
    if (c->loc.stack_frame < BE(c)->callee_save_frame_reserve)
        c->loc.stack_frame = BE(c)->callee_save_frame_reserve;
    c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 32;
    int dst = zc_alloc_temp(c);
    ir_emit_lea(c, dst, BE(c)->fp_reg, -c->loc.stack_frame);
    return dst;
}

void zc_cx_f128_store_parts(ZeroCCCompiler *c, int dst, int real, int imag) {
    zc_copy_quad_obj(c, real, dst);
    zc_copy_quad_obj(c, imag, zc_cx_f128_part_addr(c, dst, 1));
}

/* One part of a non-quad complex object, converted to a quad object. */
static int zc_cx_part_to_quad(ZeroCCCompiler *c, int part_addr,
                              const TypeInfo *el) {
    if (zc_ext80_exp_type(c, el)) return zc_ext80_as_quad(c, part_addr);
    size_t esz = el ? type_size(el) : 8;
    int half = zc_cx_elem_half_ti(el);
    if (el && zc_cx_elem_fp_ti(el)) {
        if (esz != 2 && esz != 4 && esz != 8 && esz != 16) esz = 8;
        int v = zc_cx_load_fp_part(c, part_addr, esz, half);
        return zc_emit_f128_from_double(c, v);
    }
    int v = zc_alloc_temp(c);
    if (esz == 1) ir_emit_load_byte(c, v, part_addr);
    else if (esz == 2) ir_emit_load_16(c, v, part_addr);
    else if (esz == 4) ir_emit_load_32(c, v, part_addr);
    else ir_emit_deref(c, v, part_addr);
    if (el) lower_extend_narrow(c, v, el);
    c->expr.is_float = 0;
    c->expr.is_128 = 0;
    return zc_emit_f128_from_int(c, v, el);
}

/* Split an already-lowered operand into quad part objects. A complex
 * operand is address-form; a scalar operand converts to (value, 0).
 * is_float describes the scalar temp's form (the expr flags may have
 * moved on since it was lowered). */
void zc_cx_f128_operand_parts(ZeroCCCompiler *c, int temp,
                              const TypeInfo *ti, int is_float,
                              int *real, int *imag) {
    if (ti && ti->kind == TYPE_KIND_COMPLEX && !is_float) {
        const TypeInfo *el = ti->details.array.base;
        if (zc_cx_f128_el_ti(c, el)) {
            *real = temp;
            *imag = zc_cx_f128_part_addr(c, temp, 1);
            return;
        }
        size_t esz = el ? type_size(el) : 8;
        if (el && zc_cx_elem_fp_ti(el) && esz != 2 && esz != 4 &&
            esz != 8 && esz != 16) esz = 8;
        int off = zc_alloc_temp(c);
        ir_emit_mov_imm(c, off, (int)esz);
        int imag_addr = zc_alloc_temp(c);
        ir_emit_add(c, imag_addr, temp, off);
        *real = zc_cx_part_to_quad(c, temp, el);
        *imag = zc_cx_part_to_quad(c, imag_addr, el);
        return;
    }
    c->expr.is_float = is_float;
    c->expr.is_128 = (ti && ti->kind == TYPE_KIND_INT128) ? 1 : 0;
    /* A brace leaf can carry the complex type while its temp is the
     * scalar double-model value; convert that, not the address. */
    *real = zc_f128_convert_temp(c, temp,
                                 (ti && ti->kind == TYPE_KIND_COMPLEX) ? NULL : ti);
    *imag = zc_emit_f128_const(c, 0, 0);
    c->expr.is_float = 0;
    c->expr.is_128 = 0;
}

/* Store a lowered complex/scalar value into a quad-complex object. */
void zc_cx_f128_convert_store(ZeroCCCompiler *c, int dst, int temp,
                              const TypeInfo *ti, int is_float) {
    if (ti && ti->kind == TYPE_KIND_COMPLEX && !is_float &&
        zc_cx_f128_el_ti(c, ti->details.array.base)) {
        if (dst != temp) zc_emit_mem_copy(c, temp, dst, 32);
        c->expr.is_float = 0;
        return;
    }
    int real, imag;
    zc_cx_f128_operand_parts(c, temp, ti, is_float, &real, &imag);
    zc_cx_f128_store_parts(c, dst, real, imag);
    c->expr.is_float = 0;
}

static int zc_cx_f128_fabs(ZeroCCCompiler *c, int addr) {
    int obj = zc_emit_f128_copy(c, addr);
    int hi = zc_f128_half(c, obj, 1);
    int mask = zc_alloc_temp(c);
    ir_emit_mov_imm(c, mask, (int64_t)0x7FFFFFFFFFFFFFFFULL);
    int cleared = zc_alloc_temp(c);
    ir_emit_and(c, cleared, hi, mask);
    zc_f128_store_high_word(c, obj, cleared);
    return obj;
}

static int zc_cx_f128_cmp0(ZeroCCCompiler *c, const char *fn,
                           int a, int b, int cc) {
    int r = zc_emit_f128_cmp_call(c, fn, a, b);
    int z = zc_alloc_temp(c);
    ir_emit_mov_imm(c, z, 0);
    int res = zc_alloc_temp(c);
    ir_emit_cmp(c, (uint32_t)r, (uint32_t)z);
    ir_emit_cond_set(c, (uint32_t)res, cc);
    return res;
}

/* Smith's scaled division in binary128, mirroring the generic complex
 * path's float/long-double algorithm (the double path delegates to
 * __divdc3; there is no __divtc3 in zero_rt). */
static int zc_cx_f128_div(ZeroCCCompiler *c, int ar, int ai, int br, int bi) {
    int dst = zc_cx_f128_new_obj(c);
    int ge = zc_cx_f128_cmp0(c, "__getf2", zc_cx_f128_fabs(c, br),
                             zc_cx_f128_fabs(c, bi), CC_GE);
    uint16_t else_label = c->ir.next_label++;
    uint16_t end_label = c->ir.next_label++;
    ir_emit_je(c, (uint32_t)ge, else_label);
    {
        int ratio = zc_emit_f128_binop(c, "__divtf3", bi, br);
        int den = zc_emit_f128_binop(c, "__addtf3", br,
                    zc_emit_f128_binop(c, "__multf3", ratio, bi));
        int rr = zc_emit_f128_binop(c, "__divtf3",
                    zc_emit_f128_binop(c, "__addtf3", ar,
                        zc_emit_f128_binop(c, "__multf3", ai, ratio)), den);
        int ri = zc_emit_f128_binop(c, "__divtf3",
                    zc_emit_f128_binop(c, "__subtf3", ai,
                        zc_emit_f128_binop(c, "__multf3", ar, ratio)), den);
        zc_cx_f128_store_parts(c, dst, rr, ri);
    }
    ir_emit_jmp(c, end_label);
    ir_emit_label(c, else_label);
    {
        int ratio = zc_emit_f128_binop(c, "__divtf3", br, bi);
        int den = zc_emit_f128_binop(c, "__addtf3", bi,
                    zc_emit_f128_binop(c, "__multf3", ratio, br));
        int rr = zc_emit_f128_binop(c, "__divtf3",
                    zc_emit_f128_binop(c, "__addtf3", ai,
                        zc_emit_f128_binop(c, "__multf3", ar, ratio)), den);
        int ri = zc_emit_f128_binop(c, "__divtf3",
                    zc_emit_f128_binop(c, "__subtf3",
                        zc_emit_f128_binop(c, "__multf3", ai, ratio), ar), den);
        zc_cx_f128_store_parts(c, dst, rr, ri);
    }
    ir_emit_label(c, end_label);
    c->expr.is_float = 0;
    return dst;
}

/* Binary operation with a _Complex _Float128 result (or ==/!= against
 * one). Operands are already lowered; ti/is_float describe each. */
int zc_cx_f128_binop(ZeroCCCompiler *c, uint32_t cop,
                     int ltemp, const TypeInfo *lti, int lfloat,
                     int rtemp, const TypeInfo *rti, int rfloat) {
    int ar, ai, br, bi;
    zc_cx_f128_operand_parts(c, ltemp, lti, lfloat, &ar, &ai);
    zc_cx_f128_operand_parts(c, rtemp, rti, rfloat, &br, &bi);
    if (cop == TK_EQ || cop == TK_NE) {
        int eqr = zc_cx_f128_cmp0(c, "__eqtf2", ar, br, CC_EQ);
        int eqi = zc_cx_f128_cmp0(c, "__eqtf2", ai, bi, CC_EQ);
        int both = zc_alloc_temp(c);
        ir_emit_and(c, both, eqr, eqi);
        if (cop == TK_NE) {
            int one = zc_alloc_temp(c);
            ir_emit_mov_imm(c, one, 1);
            int nz = zc_alloc_temp(c);
            ir_emit_xor(c, nz, both, one);
            both = nz;
        }
        c->expr.is_float = 0;
        return both;
    }
    int rr, ri;
    switch (cop) {
        case TK_PLUS:
            rr = zc_emit_f128_binop(c, "__addtf3", ar, br);
            ri = zc_emit_f128_binop(c, "__addtf3", ai, bi);
            break;
        case TK_MINUS:
            rr = zc_emit_f128_binop(c, "__subtf3", ar, br);
            ri = zc_emit_f128_binop(c, "__subtf3", ai, bi);
            break;
        case TK_STAR:
            rr = zc_emit_f128_binop(c, "__subtf3",
                    zc_emit_f128_binop(c, "__multf3", ar, br),
                    zc_emit_f128_binop(c, "__multf3", ai, bi));
            ri = zc_emit_f128_binop(c, "__addtf3",
                    zc_emit_f128_binop(c, "__multf3", ar, bi),
                    zc_emit_f128_binop(c, "__multf3", ai, br));
            break;
        case TK_SLASH:
            return zc_cx_f128_div(c, ar, ai, br, bi);
        default:
            rr = ar;
            ri = ai;
            break;
    }
    int dst = zc_cx_f128_new_obj(c);
    zc_cx_f128_store_parts(c, dst, rr, ri);
    c->expr.is_float = 0;
    return dst;
}

int zc_cx_f128_conj(ZeroCCCompiler *c, int addr) {
    int dst = zc_cx_f128_new_obj(c);
    zc_emit_mem_copy(c, addr, dst, 32);
    int imag = zc_cx_f128_part_addr(c, dst, 1);
    int hi = zc_f128_half(c, imag, 1);
    int sign = zc_alloc_temp(c);
    ir_emit_mov_imm(c, sign, (int64_t)0x8000000000000000ULL);
    int flipped = zc_alloc_temp(c);
    ir_emit_xor(c, flipped, hi, sign);
    zc_f128_store_high_word(c, imag, flipped);
    c->expr.is_float = 0;
    return dst;
}

int zc_cx_f128_truth(ZeroCCCompiler *c, int addr) {
    int r = zc_emit_f128_to_bool(c, addr);
    int i = zc_emit_f128_to_bool(c, zc_cx_f128_part_addr(c, addr, 1));
    int res = zc_alloc_temp(c);
    ir_emit_or(c, res, r, i);
    c->expr.is_float = 0;
    return res;
}
