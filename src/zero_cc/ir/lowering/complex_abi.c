/* AST Lowering - _Complex ABI placement (Sprint 974 split from
 * call.c/varargs.c for SIZ001; complex return materialization,
 * GP word slots, va_list unit reads, RV64 psABI complex paths) */

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/lowering/rv64_va_arg_lower.h"
#include "zero_cc/ir/lowering/abi_value_layout.h"
#include "zero_cc/ir/lowering/x87_ext80_complex.h"
#include "zero_cc/ir/lowering/cx_half_abi.h"

/* Sprint 400: complex return: materialize the {real, imag} pair into an aligned stack object and hand back its address. Stores the result temp in *out_temp and returns true when the call returns a _Complex value. */
bool lower_call_complex_ret(ZeroCCCompiler *c, ZeroCCType call_ret_type, size_t call_ir_idx, bool callee_uses_x87_long_double_abi, bool callee_uses_sret, int *out_temp) {
    if (!call_ret_type.is_complex) return false;
    ZcComplexLayout layout = zc_complex_result_layout(c, &call_ret_type, false);
    if (callee_uses_sret) {
        if (layout.result == ZC_CX_RET_RV_QUAD_SRET && call_ret_type.base->tag == TYPE_DOUBLE &&
            !zc_rv_cx_quad_storage(c, layout.part_bytes)) {
            /* Sprint 974: the sret buffer holds binary128 parts; the
             * internal object keeps double payloads at stride 16. */
            int buf = zc_alloc_temp(c); ir_emit_mov_reg(c, buf, VREG_0);
            c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 32;
            int obj = zc_alloc_temp(c);
            ir_emit_lea(c, obj, BE(c)->fp_reg, -c->loc.stack_frame);
            int rv = zc_cx_quad_to_double(c, buf);
            ir_emit_vstoresd(c, (uint32_t)obj, (uint32_t)rv);
            int o16 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, o16, 16);
            int buf2 = zc_alloc_temp(c);
            ir_emit_add(c, buf2, buf, o16);
            int obj2 = zc_alloc_temp(c);
            ir_emit_add(c, obj2, obj, o16);
            int iv = zc_cx_quad_to_double(c, buf2);
            ir_emit_vstoresd(c, (uint32_t)obj2, (uint32_t)iv);
            int z0 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, z0, 0);
            int o8 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, o8, 8);
            int obj3 = zc_alloc_temp(c);
            ir_emit_add(c, obj3, obj, o8);
            ir_emit_store_64(c, z0, obj3);
            int o24 = zc_alloc_temp(c);
            ir_emit_mov_imm(c, o24, 24);
            int obj4 = zc_alloc_temp(c);
            ir_emit_add(c, obj4, obj, o24);
            ir_emit_store_64(c, z0, obj4);
            c->expr.is_float = 0; *out_temp = obj; return true;
        }
        int res = zc_alloc_temp(c); ir_emit_mov_reg(c, res, VREG_0);
        c->expr.is_float = 0; *out_temp = res; return true;
    }
    /* Win64 returns an 8-byte complex in RAX. */
    if (c->tgt.isa == ISA_X86_64 && !callee_uses_x87_long_double_abi && layout.object_bytes <= 8) {
        int word = zc_alloc_temp(c);
        ir_emit_mov_reg(c, word, VREG_0);
        c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
        int addr = zc_alloc_temp(c);
        ir_emit_lea(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
        ir_emit_store_64(c, word, addr);
        c->expr.is_float = 0; *out_temp = addr; return true;
    }
    /* Materialize {real, imag} into a stack object; return its address. */
    {
        size_t cesz = layout.part_bytes, csz = layout.object_bytes;
        c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
        c->loc.stack_frame = (c->loc.stack_frame + (int32_t)csz + 7) & ~7;
        int32_t cres_off = c->loc.stack_frame;
        int caddr = TEMP_NONE;

        if (layout.floating) {
            caddr = zc_alloc_temp(c);
            ir_emit_lea(c, caddr, BE(c)->fp_reg, -cres_off);
            /* _Complex long double: x87 ST0:ST1 (526). */
            if (call_ret_type.is_long_double && callee_uses_x87_long_double_abi) {
                if (zc_zt_is_ext80_complex(c, &call_ret_type)) {
                    *out_temp = zc_ext80_complex_from_st(c);
                    return true;
                }
                c->loc.stack_frame = ((c->loc.stack_frame + 15) & ~15) + 32;
                int32_t scr_off = c->loc.stack_frame;
                zc_x87_ld_from_st0(c, -scr_off, -cres_off);
                zc_x87_ld_from_st0(c, -(scr_off - 16), -(cres_off - 16));
                c->expr.is_float = 0;
                *out_temp = caddr;
                return true;
            }
            if (call_ir_idx < ir_get_count(c)) {
                /* Keep VREG_F0/VREG_F1 (xmm0/xmm1) live across the call */
                Instr *li = (Instr*)&ir_get_buffer(c)[call_ir_idx];
                li->call_ret_size = (uint8_t)(csz & 0xFF);
            }
            if (layout.result == ZC_CX_RET_HALF) {
                zc_cx_half_ret_regs(c, caddr, false);
            } else if (layout.result == ZC_CX_RET_PACKED_F32) {
                /* x86 ABI: real low32 / imag high32 = object layout. */
                ir_emit_vstoresd(c, (uint32_t)caddr, (uint32_t)VREG_F0);
            } else if (cesz == 4) {
                /* AArch32: s0/s1 lanes of d0; AArch64 and RISC-V: two FP regs.
                 * Sprint 1024: ILP32 packed-lane decision from abi32_ret;
                 * 64-bit targets use the Sprint 1012 shared layout. */
                bool a32 = zc_target_is_32bit(c)
                    ? zc_abi32_ret(c, false, ABI32_RCLS_COMPLEX_FP32, 0, 0, 0).packed
                    : layout.result == ZC_CX_RET_A32_SPAIR;
                if (a32) ir_emit_vstoress_raw_lane(c, (uint32_t)caddr, (uint32_t)VREG_F0, 0);
                else ir_emit_vstoress_raw(c, (uint32_t)caddr, (uint32_t)VREG_F0);
                int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, 4);
                int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, caddr, o2);
                if (a32) ir_emit_vstoress_raw_lane(c, (uint32_t)a2, (uint32_t)VREG_F0, 1);
                else ir_emit_vstoress_raw(c, (uint32_t)a2, (uint32_t)VREG_F1);
            } else if (layout.result == ZC_CX_RET_A64_QUAD) {
                /* Sprint 985: q0/q1 hold binary128 parts; convert to
                 * the internal double-payload object. */
                ir_emit_vstore(c, (uint32_t)caddr, (uint32_t)VREG_F0);
                int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, 16);
                int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, caddr, o2);
                ir_emit_vstore(c, (uint32_t)a2, (uint32_t)VREG_F1);
                int rv = zc_cx_quad_to_double(c, caddr);
                int iv = zc_cx_quad_to_double(c, a2);
                ir_emit_vstoresd(c, (uint32_t)caddr, (uint32_t)rv);
                ir_emit_vstoresd(c, (uint32_t)a2, (uint32_t)iv);
                int z0 = zc_alloc_temp(c); ir_emit_mov_imm(c, z0, 0);
                int o8 = zc_alloc_temp(c); ir_emit_mov_imm(c, o8, 8);
                int a3 = zc_alloc_temp(c); ir_emit_add(c, a3, caddr, o8);
                ir_emit_store_64(c, z0, a3);
                int o24 = zc_alloc_temp(c); ir_emit_mov_imm(c, o24, 24);
                int a4 = zc_alloc_temp(c); ir_emit_add(c, a4, caddr, o24);
                ir_emit_store_64(c, z0, a4);
            } else {
                ir_emit_vstoresd(c, (uint32_t)caddr, (uint32_t)VREG_F0);
                int o2 = zc_alloc_temp(c); ir_emit_mov_imm(c, o2, (int)cesz);
                int a2 = zc_alloc_temp(c); ir_emit_add(c, a2, caddr, o2);
                ir_emit_vstoresd(c, (uint32_t)a2, (uint32_t)VREG_F1);
            }
        } else {
            /* Integer complex: save VREG_0/VREG_2 before materializing caddr
             * so register allocation cannot clobber the return register. */
            if (layout.int_pair_offset) {
                if (call_ir_idx < ir_get_count(c)) {
                    Instr *li = (Instr*)&ir_get_buffer(c)[call_ir_idx];
                    li->call_ret_size = (uint8_t)(csz & 0xFF);
                }
                int t0 = zc_alloc_temp(c);
                ir_emit_mov_reg(c, t0, VREG_0);
                int t1 = zc_alloc_temp(c);
                ir_emit_mov_reg(c, t1, VREG_2);
                caddr = zc_alloc_temp(c);
                ir_emit_lea(c, caddr, BE(c)->fp_reg, -cres_off);
                ir_emit_store(c, t0, BE(c)->fp_reg, -cres_off);
                ir_emit_store(c, t1, BE(c)->fp_reg, -cres_off + (int)layout.int_pair_offset);
            } else {
                int t0 = zc_alloc_temp(c);
                ir_emit_mov_reg(c, t0, VREG_0);
                caddr = zc_alloc_temp(c);
                ir_emit_lea(c, caddr, BE(c)->fp_reg, -cres_off);
                if (csz == 1) ir_emit_store_byte(c, t0, caddr);
                else if (csz == 2) ir_emit_store_16(c, t0, caddr);
                else if (csz == 4) ir_emit_store_32(c, t0, caddr);
                else ir_emit_store_64(c, t0, caddr);
            }
        }
        c->expr.is_float = 0;
        *out_temp = caddr;
        return true;
    }
}


/* Sprint 427: one 4-byte word of an integer _Complex argument on a 32-bit target: spill it to its own GPR/stack slot. */
void lower_call_cx_word_slot(ZeroCCCompiler *c, int val, int gp_regs_avail, int *gp_stream, int *int_arg_idx, int32_t *int_spill_offsets, uint8_t *int_spill_stack_pos, int *stack_arg_count) {
    int_spill_stack_pos[(*int_arg_idx)] = ((*gp_stream) < gp_regs_avail) ? 255 : (uint8_t)((*stack_arg_count)++);
    (*gp_stream)++;
    c->loc.stack_frame = (c->loc.stack_frame + 7) & ~7;
    c->loc.stack_frame += 8;
    int32_t slot = c->loc.stack_frame;
    ir_emit_store(c, val, BE(c)->fp_reg, -slot);
    if ((*int_arg_idx) < IR_CALL_MAX_ARGS) {
        int_spill_offsets[(*int_arg_idx)] = slot;
        (*int_arg_idx)++;
    }
}


/* Sprint 472: read one 8-byte unit of a va_list stream (fp=true -> the
 * FP save slots at ap+16/+24, else the GP slots at ap+0/+8) into `dst`,
 * with the shared overflow pointer (ap+32) as fallback when the stream
 * is exhausted. Mirrors the scalar path's stream-advance convention:
 * save slots extend downward, so the stream pointer decreases by 8 per
 * unit while the overflow pointer increases. */
void zc_va_read_unit(ZeroCCCompiler *c, int ap_addr, bool fp, int dst) {
    int off_pf = zc_alloc_temp(c);
    ir_emit_mov_imm(c, off_pf, fp ? 16 : 0);
    int addr_ptr_field = zc_alloc_temp(c);
    ir_emit_add(c, addr_ptr_field, ap_addr, off_pf);
    int off_ef = zc_alloc_temp(c);
    ir_emit_mov_imm(c, off_ef, fp ? 24 : 8);
    int addr_end_field = zc_alloc_temp(c);
    ir_emit_add(c, addr_end_field, ap_addr, off_ef);
    int off_ovf = zc_alloc_temp(c);
    ir_emit_mov_imm(c, off_ovf, 32);
    int addr_ovf_field = zc_alloc_temp(c);
    ir_emit_add(c, addr_ovf_field, ap_addr, off_ovf);
    int hp = zc_alloc_temp(c);
    ir_emit_deref(c, hp, addr_ptr_field);
    int he = zc_alloc_temp(c);
    ir_emit_deref(c, he, addr_end_field);
    int hd = zc_alloc_temp(c);
    ir_emit_sub(c, hd, hp, he);
    uint16_t ov_lbl = c->ir.next_label++;
    uint16_t ok_lbl = c->ir.next_label++;
    ir_emit_je(c, (uint32_t)hd, ov_lbl);
    ir_emit_deref(c, dst, hp);
    int hn8 = zc_alloc_temp(c);
    ir_emit_mov_imm(c, hn8, -8);
    int hp2 = zc_alloc_temp(c);
    ir_emit_add(c, hp2, hp, hn8);
    ir_emit_store_64(c, hp2, addr_ptr_field);
    ir_emit_jmp(c, ok_lbl);
    ir_emit_label(c, ov_lbl);
    int ho = zc_alloc_temp(c);
    ir_emit_deref(c, ho, addr_ovf_field);
    ir_emit_deref(c, dst, ho);
    int ho8 = zc_alloc_temp(c);
    ir_emit_mov_imm(c, ho8, 8);
    int ho2 = zc_alloc_temp(c);
    ir_emit_add(c, ho2, ho, ho8);
    ir_emit_store_64(c, ho2, addr_ovf_field);
    ir_emit_label(c, ok_lbl);
}

/* x86-64 va_arg of _Complex double: two FP units from one place. With one XMM
 * slot left both come from the overflow area and the slot stays for a later
 * argument, so the FP cursor is parked on its end for the two reads. */
static void zc_va_jump_if_one_fp_left(ZeroCCCompiler *c, int saved_off, int addr_end_field,
                                      uint16_t yes, uint16_t no) {
    int saved = zc_alloc_temp(c);
    ir_emit_load(c, saved, BE(c)->fp_reg, -saved_off);
    int m8 = zc_alloc_temp(c);
    ir_emit_mov_imm(c, m8, -8);
    int next = zc_alloc_temp(c);
    ir_emit_add(c, next, saved, m8);
    int end = zc_alloc_temp(c);
    ir_emit_deref(c, end, addr_end_field);
    int diff = zc_alloc_temp(c);
    ir_emit_sub(c, diff, next, end);
    ir_emit_je(c, (uint32_t)diff, yes);
    ir_emit_jmp(c, no);
}

/* The two eightbytes of a 16-byte complex share one bank (FP for _Complex
 * double, GP for _Complex long long) and never straddle it and the stack. */
void zc_va_read_cx_pair(ZeroCCCompiler *c, int ap_addr, int obj, bool fp) {
    int ptr_off = zc_alloc_temp(c);
    ir_emit_mov_imm(c, ptr_off, fp ? 16 : 0);
    int addr_ptr_field = zc_alloc_temp(c);
    ir_emit_add(c, addr_ptr_field, ap_addr, ptr_off);
    int end_off = zc_alloc_temp(c);
    ir_emit_mov_imm(c, end_off, fp ? 24 : 8);
    int addr_end_field = zc_alloc_temp(c);
    ir_emit_add(c, addr_end_field, ap_addr, end_off);
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    int saved_off = c->loc.stack_frame;
    int cursor = zc_alloc_temp(c);
    ir_emit_deref(c, cursor, addr_ptr_field);
    ir_emit_store(c, cursor, BE(c)->fp_reg, -saved_off);
    uint16_t park = c->ir.next_label++, read = c->ir.next_label++;
    uint16_t restore = c->ir.next_label++, done = c->ir.next_label++;
    zc_va_jump_if_one_fp_left(c, saved_off, addr_end_field, park, read);
    ir_emit_label(c, park);
    int end = zc_alloc_temp(c);
    ir_emit_deref(c, end, addr_end_field);
    ir_emit_store_64(c, end, addr_ptr_field);
    ir_emit_label(c, read);
    int re = zc_alloc_temp(c), im = zc_alloc_temp(c);
    zc_va_read_unit(c, ap_addr, fp, re);
    zc_va_read_unit(c, ap_addr, fp, im);
    ir_emit_store_64(c, re, obj);
    int o8 = zc_alloc_temp(c);
    ir_emit_mov_imm(c, o8, 8);
    int obj_im = zc_alloc_temp(c);
    ir_emit_add(c, obj_im, obj, o8);
    ir_emit_store_64(c, im, obj_im);
    zc_va_jump_if_one_fp_left(c, saved_off, addr_end_field, restore, done);
    ir_emit_label(c, restore);
    int back = zc_alloc_temp(c);
    ir_emit_load(c, back, BE(c)->fp_reg, -saved_off);
    ir_emit_store_64(c, back, addr_ptr_field);
    ir_emit_label(c, done);
}

/* RISC-V named wide floating _Complex placement. It
 * arrives by reference (pointer saved in the sym slot, materialization
 * deferred to zc_cx_rv_convert_params); float/double that does not
 * wholly fit the remaining fa registers falls back to the GP stream
 * whole (float packed one word, double two words), then the stack.
 * Returns true when the parameter was placed here. */
bool zc_cx_rv_param_incoming(ZeroCCCompiler *c, bool nested, bool variadic, int32_t esz,
                             int32_t sym_off, int xmm_idx, int *int_idx,
                             int *stack_idx, ZcRvCxParamCopy *copy, int *count) {
    ZcComplexLayout layout = zc_complex_layout(c, (size_t)esz, 0, true);
    int fp_left = BE(c)->conv->fp_arg_reg_count - xmm_idx;
    bool rv32_ref = zc_rv32_va_named_cx_ref(c, (size_t)esz, variadic, fp_left);
    if (c->tgt.isa != ISA_RISCV64 && c->tgt.isa != ISA_RISCV32) return false;
    ZcComplexArgRoute route = rv32_ref ? ZC_CX_ARG_RV32_REF
                                      : zc_complex_arg_route(c, layout, nested, false, fp_left);
    if (route == ZC_CX_ARG_RV64_QUAD_REF || route == ZC_CX_ARG_RV32_REF) {
        if (*int_idx < BE(c)->conv->int_arg_reg_count) {
            ir_emit_param_save_int(c, *int_idx, sym_off);
            (*int_idx)++;
        } else {
            int32_t caller_off = zc_target_caller_arg_offset(c) + zc_target_slot_size(c) * (*stack_idx);
            ir_emit_load(c, VREG_0, BE(c)->fp_reg, caller_off);
            ir_emit_store(c, VREG_0, BE(c)->fp_reg, -sym_off);
            (*stack_idx)++;
        }
        if (*count < 64) copy[(*count)++] = (ZcRvCxParamCopy){sym_off, (unsigned)esz * 2};
        return true;
    }
    if (route == ZC_CX_ARG_RV64_GP) {
        int words = (int)zc_complex_rv64_gp_words((size_t)esz);
        for (int w = 0; w < words; w++) {
            int32_t dst = sym_off - w * 8;
            if (*int_idx < BE(c)->conv->int_arg_reg_count) {
                ir_emit_param_save_int(c, *int_idx, dst);
                (*int_idx)++;
            } else {
                int32_t caller_off = zc_target_caller_arg_offset(c) + 8 * (*stack_idx);
                ir_emit_load(c, VREG_0, BE(c)->fp_reg, caller_off);
                ir_emit_store(c, VREG_0, BE(c)->fp_reg, -dst);
                (*stack_idx)++;
            }
        }
        return true;
    }
    return false;
}

/* RV64 by-reference parameters already have binary128 components on the
 * ABI boundary. A hosted callee copies the caller's object without rounding. */
void zc_cx_rv_convert_params(ZeroCCCompiler *c, const ZcRvCxParamCopy *copy, int count) {
    for (int q = 0; q < count; q++) {
        int32_t dst_off = copy[q].dst_off;
        int pt = zc_alloc_temp(c);
        ir_emit_load(c, pt, BE(c)->fp_reg, -dst_off);
        if (copy[q].bytes == 16 || zc_rv_cx_quad_storage(c, 16)) {
            int dst = zc_alloc_temp(c);
            ir_emit_lea(c, dst, BE(c)->fp_reg, -dst_off);
            zc_emit_mem_copy(c, pt, dst, copy[q].bytes);
            continue;
        }
        int rv = zc_cx_quad_to_double(c, pt);
        ir_emit_fstore(c, (uint32_t)rv, TEMP_NONE, -dst_off);
        int o16 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o16, 16);
        int pt2 = zc_alloc_temp(c);
        ir_emit_add(c, pt2, pt, o16);
        int iv = zc_cx_quad_to_double(c, pt2);
        ir_emit_fstore(c, (uint32_t)iv, TEMP_NONE, -(dst_off - 16));
        int z0 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, z0, 0);
        ir_emit_store(c, z0, BE(c)->fp_reg, -(dst_off - 8));
        ir_emit_store(c, z0, BE(c)->fp_reg, -(dst_off - 24));
    }
}

/* Sprint 974: RV64 _Complex long double return: the sret object
 * holds true binary128 parts; jump to the epilogue with the sret
 * pointer in the return register. */
bool zc_cx_rv_sret_return(ZeroCCCompiler *c, int caddr, int32_t sret_off) {
    int dst = zc_alloc_temp(c);
    ir_emit_load(c, dst, BE(c)->fp_reg, -sret_off);
    if (zc_rv_cx_quad_storage(c, 16)) {
        zc_emit_mem_copy(c, caddr, dst, 32);
        ir_emit_load(c, VREG_0, BE(c)->fp_reg, -sret_off);
        c->expr.is_float = 0;
        ir_emit_jmp(c, c->lowering.epilogue_label);
        return true;
    }
    int rv = zc_cx_load_fp_part(c, caddr, 16, 0);
    zc_cx_double_to_quad(c, dst, rv);
    int o16 = zc_alloc_temp(c);
    ir_emit_mov_imm(c, o16, 16);
    int sa = zc_alloc_temp(c);
    ir_emit_add(c, sa, caddr, o16);
    int da = zc_alloc_temp(c);
    ir_emit_add(c, da, dst, o16);
    int iv = zc_cx_load_fp_part(c, sa, 16, 0);
    zc_cx_double_to_quad(c, da, iv);
    ir_emit_load(c, VREG_0, BE(c)->fp_reg, -sret_off);
    c->expr.is_float = 0;
    ir_emit_jmp(c, c->lowering.epilogue_label);
    return true;
}

/* Sprint 974: va_start slot accounting mirroring the RV64 psABI
 * named _Complex placement (see zc_cx_rv_param_incoming). */
void zc_cx_rv_va_start_count(size_t el_size, int fp_regs, int gp_regs,
                             int *fp_idx, int *gp_idx, int *stack_named) {
    ZcComplexArgRoute route = zc_complex_rv64_arg_route(el_size, false, fp_regs - *fp_idx);
    if (route == ZC_CX_ARG_RV64_FP) {
        *fp_idx += 2;
    } else {
        int words = (int)zc_complex_rv64_gp_words(el_size);
        for (int w = 0; w < words; w++) {
            if (*gp_idx < gp_regs) (*gp_idx)++; else (*stack_named)++;
        }
    }
}

/* Sprint 974: RV64 anonymous variadic floating _Complex rides the
 * GP stream: float packed in one word, double as two words, long
 * double by reference to a binary128 caller copy. Returns the
 * internal object address, or TEMP_NONE to fall through. */
int zc_cx_rv_va_arg(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                    ZeroCCASTNode *node, size_t el_sz) {
    int ap_addr = zero_cc_lower_lvalue_addr(c, arena, node->left);
    if (ap_addr == TEMP_NONE) return TEMP_NONE;
    c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
    c->loc.stack_frame += (int32_t)(el_sz * 2 > 16 ? el_sz * 2 : 16);
    int obj = zc_alloc_temp(c);
    ir_emit_lea(c, obj, BE(c)->fp_reg, -c->loc.stack_frame);
    ZcComplexArgRoute route = zc_complex_rv64_arg_route(el_sz, true, 0);
    if (route == ZC_CX_ARG_RV64_GP && zc_complex_rv64_gp_words(el_sz) == 1) {
        int wv = zc_alloc_temp(c);
        int slot = zc_rv64_va_take(c, ap_addr, 8, false);
        ir_emit_deref(c, wv, slot);
        ir_emit_store_64(c, wv, obj);
    } else if (route == ZC_CX_ARG_RV64_GP) {
        int rv = zc_alloc_temp(c);
        int slot = zc_rv64_va_take(c, ap_addr, 16, false);
        ir_emit_deref(c, rv, slot);
        ir_emit_store_64(c, rv, obj);
        int iv = zc_alloc_temp(c);
        ir_emit_deref(c, iv, zc_rv64_va_add(c, slot, 8));
        int o8 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o8, 8);
        int obj2 = zc_alloc_temp(c);
        ir_emit_add(c, obj2, obj, o8);
        ir_emit_store_64(c, iv, obj2);
    } else {
        int pt = zc_alloc_temp(c);
        int slot = zc_rv64_va_take(c, ap_addr, 8, false);
        ir_emit_deref(c, pt, slot);
        if (zc_rv_cx_quad_storage(c, el_sz)) {
            zc_emit_mem_copy(c, pt, obj, 32);
            c->expr.is_float = 0;
            return obj;
        }
        int rv = zc_cx_quad_to_double(c, pt);
        ir_emit_vstoresd(c, (uint32_t)obj, (uint32_t)rv);
        int o16 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o16, 16);
        int pt2 = zc_alloc_temp(c);
        ir_emit_add(c, pt2, pt, o16);
        int iv = zc_cx_quad_to_double(c, pt2);
        int obj2 = zc_alloc_temp(c);
        ir_emit_add(c, obj2, obj, o16);
        ir_emit_vstoresd(c, (uint32_t)obj2, (uint32_t)iv);
        int z0 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, z0, 0);
        int o8 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o8, 8);
        int obj3 = zc_alloc_temp(c);
        ir_emit_add(c, obj3, obj, o8);
        ir_emit_store_64(c, z0, obj3);
        int o24 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, o24, 24);
        int obj4 = zc_alloc_temp(c);
        ir_emit_add(c, obj4, obj, o24);
        ir_emit_store_64(c, z0, obj4);
    }
    c->expr.is_float = 0;
    return obj;
}

/* Scalar and narrower complex actuals enter as model doubles. Box the
 * converted object before passing the RV32 GP reference. */
int zc_rv32_box_cx_double(ZeroCCCompiler *c, int re, int im) {
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 16;
    int32_t slot = c->loc.stack_frame;
    ir_emit_fstore(c, (uint32_t)re, TEMP_NONE, -slot);
    ir_emit_fstore(c, (uint32_t)im, TEMP_NONE, -(slot - 8));
    int box = zc_alloc_temp(c);
    ir_emit_lea(c, box, BE(c)->fp_reg, -slot);
    return box;
}
