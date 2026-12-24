/* Shared helpers for the SIMD vendor-intrinsic lowering handlers
 * (split out of lowering/builtins/builtins.c, 2026-12-02).  Bodies are
 * verbatim moves; only the `static` storage class was dropped. */
#include "zero_cc/simd/builtins/ast_lowering_simd.h"
#include "zero_cc/isa/isa_backend_avx512.h"
#include "zero_cc/isa/isa_backend_simd128.h"
#include "zero_cc/isa/isa_backend_simd256.h"

void zc_simd_builtin_args(ZeroCCASTArena *arena, ZeroCCASTNode *node, ASTRef out[5]) {
    out[0] = node->right;
    for (int i = 1; i < 5; i++) {
        ZeroCCASTNode *n = out[i-1] ? zero_cc_ast_get(arena, out[i-1]) : NULL;
        out[i] = n ? n->next : AST_NULL;
    }
}

/* Builtin emit helpers (bitops/overflow/atomics/const_eval/objsize) -> lowering/builtins/helpers.c,
 * va_start/va_arg -> lowering/varargs.c (Sprint 114). */

/* Allocate a 16-byte aligned stack slot for a 128-bit SIMD vector result
 * and emit LEA into a fresh address temp. */
int zc_simd_alloc_res128(ZeroCCCompiler *c, int32_t *off_out) {
    c->loc.stack_frame = (c->loc.stack_frame + 16 + 15) & ~15;
    int32_t res_off = c->loc.stack_frame;
    if (off_out) *off_out = res_off;
    int res_addr = zc_alloc_temp(c);
    ir_emit_lea(c, res_addr, BE(c)->fp_reg, -res_off);
    return res_addr;
}

/* Offset a vector base address temp by `byte_off` bytes. */
int zc_simd_lane_addr(ZeroCCCompiler *c, int base_addr, size_t byte_off) {
    if (byte_off == 0) return base_addr;
    int off_t = zc_alloc_temp(c);
    ir_emit_mov_imm(c, off_t, (int64_t)byte_off);
    int lane_t = zc_alloc_temp(c);
    ir_emit_add(c, lane_t, base_addr, off_t);
    return lane_t;
}

static bool zc_rv64_needs_scalar128(const ZeroCCCompiler *c) {
    return c->tgt.isa == ISA_RISCV64 && !c->tgt.has_rvv && !c->tgt.has_zvfhmin;
}

/* Backend emitter availability does not imply the target turned on V. */
bool zc_simd_has_hw128(const ZeroCCCompiler *c) {
    if (zc_rv64_needs_scalar128(c)) return false;
    return zc_target_has_simd(c) && (BE(c)->simd128 && BE(c)->simd128->emit_vload) && (BE(c)->simd128 && BE(c)->simd128->emit_vstore);
}

void zc_simd_emit_vload(ZeroCCCompiler *c, int vt, int addr) {
    ir_emit(c, (Instr){.op = OP_VLOAD, .temp_dest = (uint32_t)vt,
                       .temp_src1 = (uint32_t)addr, .temp_src2 = TEMP_NONE,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

void zc_simd_emit_vstore(ZeroCCCompiler *c, int addr, int vt) {
    ir_emit(c, (Instr){.op = OP_VSTORE, .temp_dest = TEMP_NONE,
                       .temp_src1 = (uint32_t)addr, .temp_src2 = (uint32_t)vt,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

void zc_simd_emit_vbin(ZeroCCCompiler *c, Opcode op, int vr, int va, int vb) {
    ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr,
                       .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

/* Copy 16 bytes between vector addresses, including unaligned builtin operands. */
void zc_simd_copy128(ZeroCCCompiler *c, int dst_addr, int src_addr) {
    if (zc_simd_has_hw128(c)) {
        int vt = zc_alloc_temp(c);
        zc_simd_emit_vload(c, vt, src_addr);
        zc_simd_emit_vstore(c, dst_addr, vt);
        return;
    }
    if (zc_rv64_needs_scalar128(c)) {
        /* RV64GC does not guarantee misaligned word accesses. Load the
         * vector value before any store, as on the hardware path. */
        int byte[16];
        for (size_t i = 0; i < 16; i++) {
            int sa = zc_simd_lane_addr(c, src_addr, i);
            byte[i] = zc_alloc_temp(c);
            ir_emit_load_byte(c, byte[i], sa);
        }
        for (size_t i = 0; i < 16; i++) {
            int da = zc_simd_lane_addr(c, dst_addr, i);
            ir_emit_store_byte(c, byte[i], da);
        }
        return;
    }
    for (size_t i = 0; i < 4; i++) {
        int sa = zc_simd_lane_addr(c, src_addr, i * 4);
        int da = zc_simd_lane_addr(c, dst_addr, i * 4);
        int tmp = zc_alloc_temp(c);
        ir_emit_load_32(c, tmp, sa);
        ir_emit_store_32(c, tmp, da);
    }
}

/* Allocate a 32-byte aligned stack slot for a 256-bit AVX vector result. */
int zc_simd_alloc_res256(ZeroCCCompiler *c, int32_t *off_out) {
    c->loc.stack_frame = (c->loc.stack_frame + 32 + 31) & ~31;
    int32_t res_off = c->loc.stack_frame;
    if (off_out) *off_out = res_off;
    int res_addr = zc_alloc_temp(c);
    ir_emit_lea(c, res_addr, BE(c)->fp_reg, -res_off);
    return res_addr;
}

/* True when the active target implements 256-bit hardware vector load/store. */
bool zc_simd_has_hw256(const ZeroCCCompiler *c) {
    return c->tgt.has_avx && c->tgt.isa == ISA_X86_64 && (BE(c)->simd256 && BE(c)->simd256->emit_v256_load) && (BE(c)->simd256 && BE(c)->simd256->emit_v256_store);
}

void zc_simd_emit_v256_load(ZeroCCCompiler *c, int vt, int addr) {
    ir_emit(c, (Instr){.op = OP_V256_LOAD, .temp_dest = (uint32_t)vt,
                       .temp_src1 = (uint32_t)addr, .temp_src2 = TEMP_NONE,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

void zc_simd_emit_v256_store(ZeroCCCompiler *c, int addr, int vt) {
    ir_emit(c, (Instr){.op = OP_V256_STORE, .temp_dest = TEMP_NONE,
                       .temp_src1 = (uint32_t)addr, .temp_src2 = (uint32_t)vt,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

void zc_simd_emit_v256_bin(ZeroCCCompiler *c, Opcode op, int vr, int va, int vb) {
    ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr,
                       .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

/* Copy 32 bytes between vector addresses (hardware AVX when available, else 8x32-bit). */
void zc_simd_copy256(ZeroCCCompiler *c, int dst_addr, int src_addr) {
    if (zc_simd_has_hw256(c)) {
        c->tgt.used_avx = true;
        int vt = zc_alloc_temp(c);
        zc_simd_emit_v256_load(c, vt, src_addr);
        zc_simd_emit_v256_store(c, dst_addr, vt);
        return;
    }
    for (size_t i = 0; i < 8; i++) {
        int sa = zc_simd_lane_addr(c, src_addr, i * 4);
        int da = zc_simd_lane_addr(c, dst_addr, i * 4);
        int tmp = zc_alloc_temp(c);
        ir_emit_load_32(c, tmp, sa);
        ir_emit_store_32(c, tmp, da);
    }
}

int zc_simd_alloc_res512(ZeroCCCompiler *c, int32_t *off_out) {
    c->loc.stack_frame = (c->loc.stack_frame + 64 + 63) & ~63;
    int32_t res_off = c->loc.stack_frame;
    if (off_out) *off_out = res_off;
    int res_addr = zc_alloc_temp(c);
    ir_emit_lea(c, res_addr, BE(c)->fp_reg, -res_off);
    return res_addr;
}

/* True when the active target implements 512-bit hardware vector load/store. */
bool zc_simd_has_hw512(const ZeroCCCompiler *c) {
    return c->tgt.has_avx512f && c->tgt.isa == ISA_X86_64 && (BE(c)->avx512 && BE(c)->avx512->emit_v512_load) && (BE(c)->avx512 && BE(c)->avx512->emit_v512_store);
}

void zc_simd_emit_v512_load(ZeroCCCompiler *c, int vt, int addr) {
    ir_emit(c, (Instr){.op = OP_V512_LOAD, .temp_dest = (uint32_t)vt,
                       .temp_src1 = (uint32_t)addr, .temp_src2 = TEMP_NONE,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

void zc_simd_emit_v512_store(ZeroCCCompiler *c, int addr, int vt) {
    ir_emit(c, (Instr){.op = OP_V512_STORE, .temp_dest = TEMP_NONE,
                       .temp_src1 = (uint32_t)addr, .temp_src2 = (uint32_t)vt,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

void zc_simd_emit_v512_bin(ZeroCCCompiler *c, Opcode op, int vr, int va, int vb) {
    ir_emit(c, (Instr){.op = op, .temp_dest = (uint32_t)vr,
                       .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb,
                       .flags_out = 0xFF, .flags_in = 0xFF});
}

/* Copy 64 bytes between vector addresses (hardware AVX-512 when available, else 16x32-bit). */
void zc_simd_copy512(ZeroCCCompiler *c, int dst_addr, int src_addr) {
    if (zc_simd_has_hw512(c)) {
        c->tgt.used_avx512 = true;
        c->tgt.used_avx = true;
        int vt = zc_alloc_temp(c);
        zc_simd_emit_v512_load(c, vt, src_addr);
        zc_simd_emit_v512_store(c, dst_addr, vt);
        return;
    }
    for (size_t i = 0; i < 16; i++) {
        int sa = zc_simd_lane_addr(c, src_addr, i * 4);
        int da = zc_simd_lane_addr(c, dst_addr, i * 4);
        int tmp = zc_alloc_temp(c);
        ir_emit_load_32(c, tmp, sa);
        ir_emit_store_32(c, tmp, da);
    }
}

/* Scalar emulation of AVX-512 32-bit integer min/max (alu 8..11 = min_s, max_s,
 * min_u, max_u).  Operates on 64-bit extended lane values so a-b cannot wrap:
 * m = (a-b) & ((a-b)>>63); min = b + m; max = a - m. */
void zc_simd_emul_minmax32(ZeroCCCompiler *c, int vr, int va, int vb, int alu) {
    bool is_signed = (alu == 8 || alu == 9);
    bool is_max = (alu == 9 || alu == 11);
    int a64 = va, b64 = vb; /* lane temps are scratch: extend in place to 64 bits */
    if (is_signed) { ir_emit_sext(c, a64, 4); ir_emit_sext(c, b64, 4); }
    else           { ir_emit_zext(c, a64, 4); ir_emit_zext(c, b64, 4); }
    int diff = zc_alloc_temp(c), sh = zc_alloc_temp(c), s63 = zc_alloc_temp(c), m = zc_alloc_temp(c);
    ir_emit_sub(c, (uint32_t)diff, (uint32_t)a64, (uint32_t)b64);
    ir_emit_mov_imm(c, (uint32_t)s63, 63);
    ir_emit_sar(c, sh, diff, s63);
    ir_emit_and(c, m, diff, sh);
    if (is_max) ir_emit_sub(c, (uint32_t)vr, (uint32_t)a64, (uint32_t)m);
    else        ir_emit_add(c, (uint32_t)vr, (uint32_t)b64, (uint32_t)m);
}

/* Scalar emulation of AVX-512 64-bit integer min/max (Sprint 278) */
void zc_simd_emul_minmax64(ZeroCCCompiler *c, int vr, int va, int vb, int alu) {
    uint8_t cc_code = (alu == 8) ? CC_LT :
                      ((alu == 9) ? CC_GT :
                      ((alu == 10) ? CC_FLT_LT : CC_FLT_GT));
    ir_emit(c, (Instr){.op = OP_CMP, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)va, .temp_src2 = (uint32_t)vb, .width = 8});
    int cond_t = zc_alloc_temp(c);
    int mask_t = zc_alloc_temp(c);
    int diff_t = zc_alloc_temp(c);
    int diff_m = zc_alloc_temp(c);
    ir_emit_cond_set(c, (uint32_t)cond_t, cc_code);
    ir_emit_neg(c, mask_t, cond_t);
    ir_emit_xor(c, diff_t, va, vb);
    ir_emit_and(c, diff_m, diff_t, mask_t);
    ir_emit_xor(c, vr, vb, diff_m);
}

/* Scalar emulation of AVX-512CD conflict detection (Sprint 278) */
void zc_simd_emul_conflict(ZeroCCCompiler *c, int res_addr, int src_addr, size_t esz, int k_val, int mask_mode, int src_orig_addr) {
    size_t lanes = 64 / esz;
    if (mask_mode == 1 && src_orig_addr) {
        zc_simd_copy512(c, res_addr, src_orig_addr);
    } else {
        int zt = zc_alloc_temp(c);
        ir_emit_mov_imm(c, zt, 0);
        for (size_t i = 0; i < 16; i++) {
            int da = zc_simd_lane_addr(c, res_addr, i * 4);
            ir_emit_store_32(c, zt, da);
        }
    }
    for (size_t i = 0; i < lanes; i++) {
        uint16_t l_skip = 0;
        if (mask_mode > 0) {
            int t_mask = zc_alloc_temp(c);
            ir_emit_mov_imm(c, t_mask, (int64_t)1 << i);
            int t_bit = zc_alloc_temp(c);
            ir_emit_and(c, t_bit, k_val, t_mask);
            l_skip = (uint16_t)c->ir.next_label++;
            ir_emit_je(c, (uint32_t)t_bit, l_skip);
        }
        int cur_res = zc_alloc_temp(c);
        ir_emit_mov_imm(c, cur_res, 0);
        int li = zc_simd_lane_addr(c, src_addr, i * esz);
        int ti = zc_alloc_temp(c);
        if (esz == 4) ir_emit_load_32(c, ti, li);
        else          ir_emit_deref(c, ti, li);

        for (size_t j = 0; j < i; j++) {
            int lj = zc_simd_lane_addr(c, src_addr, j * esz);
            int tj = zc_alloc_temp(c);
            if (esz == 4) ir_emit_load_32(c, tj, lj);
            else          ir_emit_deref(c, tj, lj);
            ir_emit(c, (Instr){.op = OP_CMP, .temp_dest = TEMP_NONE, .temp_src1 = (uint32_t)ti, .temp_src2 = (uint32_t)tj, .width = (uint8_t)esz});
            int cond = zc_alloc_temp(c);
            ir_emit_cond_set(c, (uint32_t)cond, CC_EQ);
            int bit = zc_alloc_temp(c);
            int shift = zc_alloc_temp(c);
            ir_emit_mov_imm(c, shift, (int64_t)j);
            ir_emit_shl(c, bit, cond, shift);
            ir_emit_or(c, cur_res, cur_res, bit);
        }
        int lr = zc_simd_lane_addr(c, res_addr, i * esz);
        if (esz == 4) ir_emit_store_32(c, cur_res, lr);
        else          ir_emit_store_64(c, cur_res, lr);

        if (mask_mode > 0) {
            ir_emit_label(c, l_skip);
        }
    }
}

/* Scalar emulation of AVX-512 expand (Sprint 278) */
void zc_simd_emul_expand(ZeroCCCompiler *c, int res_addr, int src_addr, size_t esz, int k_val, int mask_mode, int src_orig_addr) {
    size_t lanes = 64 / esz;
    if (mask_mode == 1 && src_orig_addr) {
        zc_simd_copy512(c, res_addr, src_orig_addr);
    } else {
        int zt = zc_alloc_temp(c);
        ir_emit_mov_imm(c, zt, 0);
        for (size_t i = 0; i < 16; i++) {
            int da = zc_simd_lane_addr(c, res_addr, i * 4);
            ir_emit_store_32(c, zt, da);
        }
    }
    int t_curr = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t_curr, 0);
    int t_esz = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t_esz, (int64_t)esz);
    int t_one = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t_one, 1);

    for (size_t i = 0; i < lanes; i++) {
        int t_mask = zc_alloc_temp(c);
        ir_emit_mov_imm(c, t_mask, (int64_t)1 << i);
        int t_bit = zc_alloc_temp(c);
        ir_emit_and(c, t_bit, k_val, t_mask);
        uint16_t l_skip = (uint16_t)c->ir.next_label++;
        ir_emit_je(c, (uint32_t)t_bit, l_skip);

        int t_off = zc_alloc_temp(c);
        ir_emit_mul(c, t_off, t_curr, t_esz);
        int lsrc = zc_alloc_temp(c);
        ir_emit_add(c, lsrc, src_addr, t_off);

        int ldst = zc_simd_lane_addr(c, res_addr, i * esz);
        int tval = zc_alloc_temp(c);
        if (esz == 4) {
            ir_emit_load_32(c, tval, lsrc);
            ir_emit_store_32(c, tval, ldst);
        } else {
            ir_emit_deref(c, tval, lsrc);
            ir_emit_store_64(c, tval, ldst);
        }
        ir_emit_add(c, t_curr, t_curr, t_one);

        ir_emit_label(c, l_skip);
    }
}

/* Scalar emulation of AVX-512 compress (Sprint 278) */
void zc_simd_emul_compress(ZeroCCCompiler *c, int res_addr, int src_addr, size_t esz, int k_val, int mask_mode, int src_orig_addr) {
    size_t lanes = 64 / esz;
    if (mask_mode == 1 && src_orig_addr) {
        zc_simd_copy512(c, res_addr, src_orig_addr);
    } else {
        int zt = zc_alloc_temp(c);
        ir_emit_mov_imm(c, zt, 0);
        for (size_t i = 0; i < 16; i++) {
            int da = zc_simd_lane_addr(c, res_addr, i * 4);
            ir_emit_store_32(c, zt, da);
        }
    }
    int t_curr = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t_curr, 0);
    int t_esz = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t_esz, (int64_t)esz);
    int t_one = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t_one, 1);

    for (size_t i = 0; i < lanes; i++) {
        int t_mask = zc_alloc_temp(c);
        ir_emit_mov_imm(c, t_mask, (int64_t)1 << i);
        int t_bit = zc_alloc_temp(c);
        ir_emit_and(c, t_bit, k_val, t_mask);
        uint16_t l_skip = (uint16_t)c->ir.next_label++;
        ir_emit_je(c, (uint32_t)t_bit, l_skip);

        int lsrc = zc_simd_lane_addr(c, src_addr, i * esz);
        int t_off = zc_alloc_temp(c);
        ir_emit_mul(c, t_off, t_curr, t_esz);
        int ldst = zc_alloc_temp(c);
        ir_emit_add(c, ldst, res_addr, t_off);

        int tval = zc_alloc_temp(c);
        if (esz == 4) {
            ir_emit_load_32(c, tval, lsrc);
            ir_emit_store_32(c, tval, ldst);
        } else {
            ir_emit_deref(c, tval, lsrc);
            ir_emit_store_64(c, tval, ldst);
        }
        ir_emit_add(c, t_curr, t_curr, t_one);

        ir_emit_label(c, l_skip);
    }
}

/* Scalar emulation of AVX-512 gather (Sprint 280) */
void zc_simd_emul_gather(ZeroCCCompiler *c, int res_addr, int base_gpr, int idx_addr, int scale, size_t esz, int k_val, int mask_mode, int src_orig_addr) {
    size_t lanes = 64 / esz;
    if (mask_mode == 1 && src_orig_addr) {
        zc_simd_copy512(c, res_addr, src_orig_addr);
    } else {
        int zt = zc_alloc_temp(c);
        ir_emit_mov_imm(c, zt, 0);
        for (size_t i = 0; i < 16; i++) {
            int da = zc_simd_lane_addr(c, res_addr, i * 4);
            ir_emit_store_32(c, zt, da);
        }
    }
    int t_scale = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t_scale, (int64_t)scale);

    for (size_t i = 0; i < lanes; i++) {
        uint16_t l_skip = 0;
        if (mask_mode > 0) {
            int t_mask = zc_alloc_temp(c);
            ir_emit_mov_imm(c, t_mask, (int64_t)1 << i);
            int t_bit = zc_alloc_temp(c);
            ir_emit_and(c, t_bit, k_val, t_mask);
            l_skip = (uint16_t)c->ir.next_label++;
            ir_emit_je(c, (uint32_t)t_bit, l_skip);
        }

        int idx_lane = zc_simd_lane_addr(c, idx_addr, i * esz);
        int idx_val = zc_alloc_temp(c);
        if (esz == 4) ir_emit_load_32(c, idx_val, idx_lane);
        else          ir_emit_deref(c, idx_val, idx_lane);

        int mul_t = zc_alloc_temp(c);
        ir_emit_mul(c, mul_t, idx_val, t_scale);
        int eff_addr = zc_alloc_temp(c);
        ir_emit_add(c, eff_addr, base_gpr, mul_t);

        int elem_val = zc_alloc_temp(c);
        int res_lane = zc_simd_lane_addr(c, res_addr, i * esz);
        if (esz == 4) {
            ir_emit_load_32(c, elem_val, eff_addr);
            ir_emit_store_32(c, elem_val, res_lane);
        } else {
            ir_emit_deref(c, elem_val, eff_addr);
            ir_emit_store_64(c, elem_val, res_lane);
        }

        if (mask_mode > 0) {
            ir_emit_label(c, l_skip);
        }
    }
}

/* Scalar emulation of AVX-512 scatter (Sprint 280) */
void zc_simd_emul_scatter(ZeroCCCompiler *c, int base_gpr, int idx_addr, int data_addr, int scale, size_t esz, int k_val, int mask_mode) {
    size_t lanes = 64 / esz;
    int t_scale = zc_alloc_temp(c);
    ir_emit_mov_imm(c, t_scale, (int64_t)scale);

    for (size_t i = 0; i < lanes; i++) {
        uint16_t l_skip = 0;
        if (mask_mode > 0) {
            int t_mask = zc_alloc_temp(c);
            ir_emit_mov_imm(c, t_mask, (int64_t)1 << i);
            int t_bit = zc_alloc_temp(c);
            ir_emit_and(c, t_bit, k_val, t_mask);
            l_skip = (uint16_t)c->ir.next_label++;
            ir_emit_je(c, (uint32_t)t_bit, l_skip);
        }

        int idx_lane = zc_simd_lane_addr(c, idx_addr, i * esz);
        int idx_val = zc_alloc_temp(c);
        if (esz == 4) ir_emit_load_32(c, idx_val, idx_lane);
        else          ir_emit_deref(c, idx_val, idx_lane);

        int mul_t = zc_alloc_temp(c);
        ir_emit_mul(c, mul_t, idx_val, t_scale);
        int eff_addr = zc_alloc_temp(c);
        ir_emit_add(c, eff_addr, base_gpr, mul_t);

        int elem_val = zc_alloc_temp(c);
        int data_lane = zc_simd_lane_addr(c, data_addr, i * esz);
        if (esz == 4) {
            ir_emit_load_32(c, elem_val, data_lane);
            ir_emit_store_32(c, elem_val, eff_addr);
        } else {
            ir_emit_deref(c, elem_val, data_lane);
            ir_emit_store_64(c, elem_val, eff_addr);
        }

        if (mask_mode > 0) {
            ir_emit_label(c, l_skip);
        }
    }
}

/* Scalar emulation of vpermd/vpermps: res[i] = data[idx[i] & 15] (32-bit lanes). */
void zc_simd_emul_permute32(ZeroCCCompiler *c, int res_addr, int idx_addr, int data_addr) {
    for (size_t i = 0; i < 16; i++) {
        int li = zc_simd_lane_addr(c, idx_addr, i * 4);
        int t_idx = zc_alloc_temp(c);
        ir_emit_load_32(c, (uint32_t)t_idx, (uint32_t)li);
        int t15 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, (uint32_t)t15, 15);
        int t_and = zc_alloc_temp(c);
        ir_emit_and(c, t_and, t_idx, t15);
        int t2 = zc_alloc_temp(c);
        ir_emit_mov_imm(c, (uint32_t)t2, 2);
        int t_off = zc_alloc_temp(c);
        ir_emit_shl(c, t_off, t_and, t2);
        int t_src = zc_alloc_temp(c);
        ir_emit_add(c, (uint32_t)t_src, (uint32_t)data_addr, (uint32_t)t_off);
        int t_val = zc_alloc_temp(c);
        ir_emit_load_32(c, (uint32_t)t_val, (uint32_t)t_src);
        int lr = zc_simd_lane_addr(c, res_addr, i * 4);
        ir_emit_store_32(c, t_val, lr);
    }
}
