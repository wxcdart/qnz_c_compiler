/* =========================================================================
 * RISC-V 32-bit backend (Sprint 114, extracted from riscv.c).
 *
 * RV32 reuses the RV64 MC emitters wholesale - they are shared code that
 * branches on c->tgt.isa at the 32/64-bit boundary (lw vs ld, sw vs sd, ...).
 * The only RV32-specific MC code is the 4-byte prologue/leave/epilogue/
 * push/pop frame sequence below.
 *
 * Because the two vtables are identical except for a handful of fields,
 * the RV32 vtable is built at init time by copying the fully-populated
 * RV64 table and overriding the differences (riscv32_init_backend, called
 * from zero_cc_init_backends_once before the asm-pointer fill-in). This
 * keeps a single definition of every shared emitter in riscv64.c.
 * ========================================================================= */
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/lowering/abi32.h"
#include "zero_cc/isa/riscv/riscv_common.h"
#include "zero_cc/isa/riscv/riscv_pair_branch.h"
#include "zero_cc/isa/isa_backend_int128.h"
#include "zero_cc/isa/isa_backend_rvv.h"
#include "zero_cc/isa/isa_backend_simd128.h"

/* Shared 64-bit immediate loader (also used by the RV32 prologue for
 * large frames); defined in riscv64.c. */
extern void riscv64_emit_mov_imm(ZeroCCCompiler *c, int dst_reg, int64_t imm);
extern void riscv64_emit_ret(ZeroCCCompiler *c);

/* Sprint 170 (rv32 i64): the 64-bit (lo,hi) pair emitters, installed on
 * the RV32 vtable below. */
#define RV64_T2 7   /* reserved 64-bit-op scratch (Sprint 170; unallocatable on rv32) */

void riscv64_emit_add64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    riscv64_emit_add(c, RV64_T0, alo, blo);
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T2), RV_REG(RV64_T0), RV_REG(alo), 3, 0)); /* sltu t2, t0, alo */
    riscv64_emit_add(c, dhi, ahi, bhi);
    riscv64_emit_add(c, dhi, dhi, RV64_T2);
    riscv64_emit_mov_reg(c, dlo, RV64_T0);
}

void riscv64_emit_sub64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T0), RV_REG(alo), RV_REG(blo), 3, 0)); /* sltu t0, alo, blo */
    riscv64_emit_sub(c, dlo, alo, blo);
    riscv64_emit_sub(c, dhi, ahi, bhi);
    riscv64_emit_sub(c, dhi, dhi, RV64_T0);
}

void riscv64_emit_mul64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int a_hi, int blo, int bhi) {
    /* Sprint 1023: every source read precedes the dlo write. The spill
     * dispatch puts a spilled destination in-place into src1's scratch
     * pair when dst/src1/src2 all spill, so dlo == alo (and dhi == a_hi);
     * writing dlo first corrupted the mulhu and cross terms below
     * (Sprint 1001's RISC-V32 mag[1] corruption). Text twin:
     * riscv_emit_mul64_asm. */
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T0), RV_REG(alo), RV_REG(blo), 3, 1));
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T5), RV_REG(a_hi), RV_REG(blo), 0, 1));
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T2), RV_REG(alo), RV_REG(bhi), 0, 1));
    riscv64_emit_mul(c, dlo, alo, blo);
    riscv64_emit_add(c, RV64_T0, RV64_T0, RV64_T5);
    riscv64_emit_add(c, RV64_T0, RV64_T0, RV64_T2);
    riscv64_emit_mov_reg(c, dhi, RV64_T0);
}

void riscv64_emit_and64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    riscv64_emit_and(c, dlo, alo, blo); riscv64_emit_and(c, dhi, ahi, bhi);
}
void riscv64_emit_or64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    riscv64_emit_or(c, dlo, alo, blo); riscv64_emit_or(c, dhi, ahi, bhi);
}
void riscv64_emit_xor64(ZeroCCCompiler *c, int dlo, int dhi, int alo, int ahi, int blo, int bhi) {
    riscv64_emit_xor(c, dlo, alo, blo); riscv64_emit_xor(c, dhi, ahi, bhi);
}
void riscv64_emit_not64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi) {
    riscv_emit_u32(c, rv64_I(RV_REG(dlo), RV_REG(slo), 4, -1, 0x13));
    riscv_emit_u32(c, rv64_I(RV_REG(dhi), RV_REG(shi), 4, -1, 0x13));
}
void riscv64_emit_neg64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi) {
    riscv64_emit_sub(c, dlo, 0, slo);
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T0), RV_REG(dlo), 3, 1, 0x13));
    riscv_emit_u32(c, rv64_I(RV_REG(dhi), RV_REG(shi), 4, -1, 0x13));
    riscv64_emit_add(c, dhi, dhi, RV64_T0);
}

void riscv64_emit_shl64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt) {
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), 0, 0, 32, 0x13));
    riscv_emit_u32(c, rv64_B(RV_REG(cnt), RV64_T5, 4, 40));
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), 0, 0, 64, 0x13));
    riscv_emit_u32(c, rv64_B(RV_REG(cnt), RV64_T5, 4, 16));
    riscv_emit_u32(c, rv64_I(RV_REG(dlo), 0, 0, 0, 0x13));
    riscv_emit_u32(c, rv64_I(RV_REG(dhi), 0, 0, 0, 0x13));
    riscv_emit_u32(c, rv64_J(0, 56));
    riscv_emit_u32(c, rv64_I(RV_REG(dlo), 0, 0, 0, 0x13));
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T5), RV_REG(cnt), RV64_T5, 0, 0x20));
    riscv_emit_u32(c, rv64_R(RV_REG(dhi), RV_REG(slo), RV_REG(RV64_T5), 1, 0));
    riscv_emit_u32(c, rv64_J(0, 40));
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T5), RV64_T5, RV_REG(cnt), 0, 0x20));
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T2), RV_REG(slo), RV_REG(RV64_T5), 5, 0));
    riscv_emit_u32(c, rv64_R(RV_REG(dlo), RV_REG(slo), RV_REG(cnt), 1, 0));
    riscv_emit_u32(c, rv64_R(RV_REG(dhi), RV_REG(shi), RV_REG(cnt), 1, 0));
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T0), RV_REG(cnt), 0, -1, 0x13));
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T0), RV_REG(RV64_T0), 5, 31, 0x13) | (1u << 30));
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T0), RV_REG(RV64_T0), 4, -1, 0x13));
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T2), RV_REG(RV64_T2), RV_REG(RV64_T0), 7, 0));
    riscv_emit_u32(c, rv64_R(RV_REG(dhi), RV_REG(dhi), RV_REG(RV64_T2), 6, 0));
}

void riscv64_emit_shr64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt) {
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), 0, 0, 32, 0x13));
    riscv_emit_u32(c, rv64_B(RV_REG(cnt), RV64_T5, 4, 40));
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), 0, 0, 64, 0x13));
    riscv_emit_u32(c, rv64_B(RV_REG(cnt), RV64_T5, 4, 16));
    riscv_emit_u32(c, rv64_I(RV_REG(dlo), 0, 0, 0, 0x13));
    riscv_emit_u32(c, rv64_I(RV_REG(dhi), 0, 0, 0, 0x13));
    riscv_emit_u32(c, rv64_J(0, 56));
    riscv_emit_u32(c, rv64_I(RV_REG(dhi), 0, 0, 0, 0x13));
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T5), RV_REG(cnt), RV64_T5, 0, 0x20));
    riscv_emit_u32(c, rv64_R(RV_REG(dlo), RV_REG(shi), RV_REG(RV64_T5), 5, 0));
    riscv_emit_u32(c, rv64_J(0, 40));
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T5), RV64_T5, RV_REG(cnt), 0, 0x20));
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T2), RV_REG(shi), RV_REG(RV64_T5), 1, 0));
    riscv_emit_u32(c, rv64_R(RV_REG(dlo), RV_REG(slo), RV_REG(cnt), 5, 0));
    riscv_emit_u32(c, rv64_R(RV_REG(dhi), RV_REG(shi), RV_REG(cnt), 5, 0));
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), RV_REG(cnt), 0, -1, 0x13));
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), RV_REG(RV64_T5), 5, 31, 0x13) | (1u << 30));
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), RV_REG(RV64_T5), 4, -1, 0x13));
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T2), RV_REG(RV64_T2), RV_REG(RV64_T5), 7, 0));
    riscv_emit_u32(c, rv64_R(RV_REG(dlo), RV_REG(dlo), RV_REG(RV64_T2), 6, 0));
}

void riscv64_emit_sar64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi, int cnt) {
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), 0, 0, 32, 0x13));
    riscv_emit_u32(c, rv64_B(RV_REG(cnt), RV64_T5, 4, 40));
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), 0, 0, 64, 0x13));
    riscv_emit_u32(c, rv64_B(RV_REG(cnt), RV64_T5, 4, 16));
    riscv_emit_u32(c, rv64_I(RV_REG(dlo), RV_REG(shi), 5, 31, 0x13) | (1u << 30));
    riscv_emit_u32(c, rv64_I(RV_REG(dhi), RV_REG(shi), 5, 31, 0x13) | (1u << 30));
    riscv_emit_u32(c, rv64_J(0, 56));
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T5), RV_REG(cnt), RV64_T5, 0, 0x20));
    riscv_emit_u32(c, rv64_R(RV_REG(dlo), RV_REG(shi), RV_REG(RV64_T5), 5, 0x20));
    riscv_emit_u32(c, rv64_I(RV_REG(dhi), RV_REG(shi), 5, 31, 0x13) | (1u << 30));
    riscv_emit_u32(c, rv64_J(0, 40));
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T5), RV64_T5, RV_REG(cnt), 0, 0x20));
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T2), RV_REG(shi), RV_REG(RV64_T5), 1, 0));
    riscv_emit_u32(c, rv64_R(RV_REG(dhi), RV_REG(shi), RV_REG(cnt), 5, 0x20));
    riscv_emit_u32(c, rv64_R(RV_REG(dlo), RV_REG(slo), RV_REG(cnt), 5, 0));
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), RV_REG(cnt), 0, -1, 0x13));
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), RV_REG(RV64_T5), 5, 31, 0x13) | (1u << 30));
    riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), RV_REG(RV64_T5), 4, -1, 0x13));
    riscv_emit_u32(c, rv64_R(RV_REG(RV64_T2), RV_REG(RV64_T2), RV_REG(RV64_T5), 7, 0));
    riscv_emit_u32(c, rv64_R(RV_REG(dlo), RV_REG(dlo), RV_REG(RV64_T2), 6, 0));
}

void riscv64_emit_cmp64(ZeroCCCompiler *c, int a_lo, int a_hi, int b_lo, int b_hi) {
    c->lowering.cmp_is_64 = 1;
    c->lowering.cmp64_s1_lo = a_lo; c->lowering.cmp64_s1_hi = a_hi;
    c->lowering.cmp64_s2_lo = b_lo; c->lowering.cmp64_s2_hi = b_hi;
}

void riscv64_emit_mov64(ZeroCCCompiler *c, int dlo, int dhi, int slo, int shi) {
    riscv64_emit_mov_reg(c, dlo, slo); riscv64_emit_mov_reg(c, dhi, shi);
}

void riscv64_emit_load64(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset) {
    if (dlo == base) {
        riscv64_emit_load(c, dhi, base, offset + 4);
        riscv64_emit_load(c, dlo, base, offset);
    } else {
        riscv64_emit_load(c, dlo, base, offset);
        riscv64_emit_load(c, dhi, base, offset + 4);
    }
}

void riscv64_emit_store64(ZeroCCCompiler *c, int slo, int shi, int base, int32_t offset) {
    riscv64_emit_store(c, slo, base, offset);
    riscv64_emit_store(c, shi, base, offset + 4);
}

void riscv64_emit_zext32_64(ZeroCCCompiler *c, int dlo, int dhi, int src) {
    riscv64_emit_mov_reg(c, dlo, src);
    riscv64_emit_mov_imm(c, dhi, 0);
}

void riscv64_emit_sext32_64(ZeroCCCompiler *c, int dlo, int dhi, int src) {
    riscv64_emit_mov_reg(c, dlo, src);
    riscv64_emit_mov_reg(c, dhi, src);
    riscv_emit_u32(c, rv64_I(RV_REG(dhi), RV_REG(dhi), 5, 31, 0x13) | (1u << 30));
}

void riscv64_emit_trunc64_32(ZeroCCCompiler *c, int dst, int slo, int shi) {
    (void)shi;
    riscv64_emit_mov_reg(c, dst, slo);
}

void riscv64_emit_mov64_imm(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm) {
    riscv64_emit_mov_imm(c, dlo, (int32_t)(imm & 0xFFFFFFFFLL));
    riscv64_emit_mov_imm(c, dhi, (int32_t)((uint64_t)imm >> 32));
}

void riscv32_emit_ovf_trap64(ZeroCCCompiler *c, int rlo, int rhi,
                             int alo, int ahi, int blo, int bhi,
                             int width, int op) {
    if (op == ZC_OVF_OP_MUL && c->tgt.no_muldiv) {
        /* The check branches over its multiplies by fixed offsets. */
        diag_report_error_at_token(c, "64-bit overflow-checked multiply is not supported without M yet");
        return;
    }
    int skip = c->opts.sanitize_report ? 24 : 8;

    if (op == ZC_OVF_OP_DIV_ZERO || op == ZC_OVF_OP_REM_ZERO ||
        op == ZC_OVF_OP_NULL_PTR || op == ZC_OVF_OP_PTR_OVERFLOW) {
        riscv64_emit_or(c, RV64_T0, rlo, rhi);
        riscv_emit_u32(c, rv64_B(RV64_T0, 0, 1, skip));
        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, rlo, width, op);
        riscv_emit_u32(c, 0xC0001073u);
        return;
    }
    if (op == ZC_OVF_OP_VLA_BOUND) {
        riscv_emit_u32(c, rv64_B(0, RV_REG(rlo), 4, skip));
        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, rlo, width, op);
        riscv_emit_u32(c, 0xC0001073u);
        return;
    }
    if (op == ZC_OVF_OP_BOOL_ENUM) {
        riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), 0, 0, 1, 0x13));
        riscv_emit_u32(c, rv64_B(RV_REG(RV64_T5), RV_REG(rlo), 7, skip));
        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, rlo, width, op);
        riscv_emit_u32(c, 0xC0001073u);
        return;
    }
    if (op == ZC_OVF_OP_SHIFT_COUNT) {
        riscv_emit_u32(c, rv64_I(RV_REG(RV64_T5), 0, 0, width * 8, 0x13));
        riscv_emit_u32(c, rv64_B(RV_REG(rlo), 0, 5, skip));
        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, rlo, width, op);
        riscv_emit_u32(c, 0xC0001073u);
        riscv_emit_u32(c, rv64_B(RV_REG(rlo), RV64_T5, 4, skip));
        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, rlo, width, op);
        riscv_emit_u32(c, 0xC0001073u);
        return;
    }
    if (op == ZC_OVF_OP_ADD) {
        riscv64_emit_xor(c, RV64_T0, ahi, rhi);
        riscv64_emit_xor(c, RV64_T2, bhi, rhi);
        riscv64_emit_and(c, RV64_T0, RV64_T0, RV64_T2);
        riscv_emit_u32(c, rv64_B(RV64_T0, 0, 5, skip));
        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, rlo, width, op);
        riscv_emit_u32(c, 0xC0001073u);
        return;
    }
    if (op == ZC_OVF_OP_SUB) {
        riscv64_emit_xor(c, RV64_T0, rhi, ahi);
        riscv64_emit_xor(c, RV64_T2, ahi, bhi);
        riscv64_emit_and(c, RV64_T0, RV64_T0, RV64_T2);
        riscv_emit_u32(c, rv64_B(RV64_T0, 0, 5, skip));
        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, rlo, width, op);
        riscv_emit_u32(c, 0xC0001073u);
        return;
    }
    if (op == ZC_OVF_OP_MUL) {
        int trap_size = c->opts.sanitize_report ? 20 : 4;
        riscv_emit_u32(c, rv64_I(RV_REG(RV64_T0), RV_REG(alo), 5, 31, 0x13) | (1u << 30));
        riscv_emit_u32(c, rv64_B(RV_REG(ahi), RV64_T0, 1, 12));
        riscv_emit_u32(c, rv64_I(RV_REG(RV64_T0), RV_REG(blo), 5, 31, 0x13) | (1u << 30));
        riscv_emit_u32(c, rv64_B(RV_REG(bhi), RV64_T0, 0, 68 + trap_size));

        riscv_emit_u32(c, rv64_R(RV_REG(RV64_T0), RV_REG(alo), RV_REG(blo), 3, 1));
        riscv_emit_u32(c, rv64_R(RV_REG(RV64_T2), RV_REG(ahi), RV_REG(blo), 0, 1));
        riscv64_emit_add(c, RV64_T0, RV64_T0, RV64_T2);
        riscv_emit_u32(c, rv64_R(RV_REG(RV64_T5), RV_REG(RV64_T0), RV_REG(RV64_T2), 3, 0));
        riscv_emit_u32(c, rv64_R(RV_REG(RV64_T2), RV_REG(alo), RV_REG(bhi), 0, 1));
        riscv64_emit_add(c, RV64_T0, RV64_T0, RV64_T2);
        riscv_emit_u32(c, rv64_R(RV_REG(RV64_T2), RV_REG(RV64_T0), RV_REG(RV64_T2), 3, 0));
        riscv64_emit_add(c, RV64_T5, RV64_T5, RV64_T2);
        riscv_emit_u32(c, rv64_R(RV_REG(RV64_T0), RV_REG(ahi), RV_REG(blo), 2, 1));
        riscv_emit_u32(c, rv64_R(RV_REG(RV64_T2), RV_REG(bhi), RV_REG(alo), 2, 1));
        riscv64_emit_add(c, RV64_T0, RV64_T0, RV64_T2);
        riscv_emit_u32(c, rv64_R(RV_REG(RV64_T2), RV_REG(ahi), RV_REG(bhi), 0, 1));
        riscv64_emit_add(c, RV64_T0, RV64_T0, RV64_T2);
        riscv64_emit_add(c, RV64_T0, RV64_T0, RV64_T5);

        riscv_emit_u32(c, rv64_I(RV_REG(RV64_T2), RV_REG(rhi), 5, 31, 0x13) | (1u << 30));
        riscv_emit_u32(c, rv64_B(RV64_T0, RV64_T2, 0, 4 + trap_size));

        if (c->opts.sanitize_report) riscv64_emit_san_report_block(c, rlo, width, op);
        riscv_emit_u32(c, 0xC0001073u);
        return;
    }
}

#undef RV64_T2

/* RISC-V 32-bit calling convention (similar but different register sizes) */
static const int riscv32_int_arg_regs[] = {10, 11, 12, 13, 14, 15, 16, 17};  /* a0-a7 */
static const int riscv32_fp_arg_regs[] = {10, 11, 12, 13, 14, 15, 16, 17};  /* fa0-fa7 */
static const int riscv32_callee_saved_gpr[] = {8, 9, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27};  /* s0-s11 */

static const ISACallingConvention riscv32_conv = {
    .int_arg_regs = riscv32_int_arg_regs,
    .int_arg_reg_count = ABI32_RV32_CORE_REGS,
    .fp_arg_regs = riscv32_fp_arg_regs,
    .fp_arg_reg_count = ABI32_RV32_FP_REGS,
    .callee_saved_gpr = riscv32_callee_saved_gpr,
    .callee_saved_gpr_count = 12,
    .callee_save_slot_offsets = (const int32_t[]){8, 16, 24, 32, 40, 48, 56, 64, 72, 80, 88, 96},
};

/* RISC-V 32-bit backend (for ESP32-C3/C6/H2, rv32gc) */
static void riscv32_emit_prologue(ZeroCCCompiler *c, size_t stack_size, uint32_t callee_save_mask) {
    ZeroCCFunction *cur_fn = (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count)
                             ? &c->syms.functions[c->lowering.current_func_idx] : NULL;
    bool is_isr = cur_fn && cur_fn->is_interrupt;

    if (c->lowering.is_frameless && !is_isr) return;
    (void)callee_save_mask;
    int header = zc_target_caller_arg_offset(c);

    if (is_isr) {
        static const int caller_regs[15] = {5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31};
        riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, (int16_t)(-16 * 4), 0x13));
        for (int r = 0; r < 15; r++) {
            riscv_emit_u32(c, rv64_S(RV64_SP, caller_regs[r], 2, (int16_t)(r * 4), 0x23));
        }
        if (c->lowering.is_frameless) return;
    }

    if (c->lowering.frame_align > 16) {
        /* C11 _Alignas(N) realign mode (32-bit variant): save the ra/s0 pair,
         * realign SP to N, then allocate the frame below SP'. */
        size_t frame = (size_t)c->lowering.frame_delta;
        riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, (int16_t)-header, 0x13));
        riscv_emit_u32(c, rv64_S(RV64_SP, RV64_RA, 2, 4, 0x23));           /* sw ra, 4(sp) - rv32 leave expects ra at +4 */
        riscv_emit_u32(c, rv64_S(RV64_SP, RV64_S0, 2, 0, 0x23));           /* sw s0, 0(sp) */
        riscv_emit_u32(c, rv64_I(RV64_S0, RV64_SP, 0, 0, 0x13));           /* mv s0, sp */
        int mask = (~((int32_t)c->lowering.frame_align - 1)) & 0xFFF;      /* ~(N-1) */
        if (mask != 0) {
            riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 7, mask, 0x13));   /* andi sp, sp, mask */
        } else {
            /* N == 4096: 12-bit andi immediate is 0 (would zero SP). Use a
             * register mask instead. */
            riscv64_emit_mov_imm(c, RV64_T0, (int64_t)~((int64_t)c->lowering.frame_align - 1));
            riscv_emit_u32(c, rv64_R(RV64_SP, RV64_SP, RV64_T0, 7, 0));    /* and sp, sp, t0 */
        }
        if (frame <= 2047) {
            riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, (int16_t)(-(int32_t)frame), 0x13));
        } else {
            riscv64_emit_mov_imm(c, RV64_T0, (int64_t)frame);
            riscv_emit_u32(c, rv64_R(RV64_SP, RV64_SP, RV64_T0, 0, 0x20)); /* sub sp, sp, t0 */
        }
        if (cur_fn && cur_fn->has_variadic_chain)
            BE(c)->core.emit_store(c, 7 /* t2 */, zero_cc_frame_base_reg(c),
                                  zero_cc_frame_disp(c, -cur_fn->variadic_chain_off));
        return;
    }

    size_t aligned = (stack_size + 15) & ~(size_t)15;
    size_t total = aligned + (size_t)header;
    int big = (total > 2047);
    if (big) {
        riscv64_emit_mov_imm(c, RV64_T0, (int64_t)total);
        riscv_emit_u32(c, rv64_R(RV64_SP, RV64_SP, RV64_T0, 0, 0x20));  /* sub sp, sp, t0 (f7=0x20) */
        if (aligned > 2047) {
            riscv64_emit_mov_imm(c, 6 /* t1 */, (int64_t)aligned);
            riscv_emit_u32(c, rv64_R(6 /* t1 */, RV64_SP, 6 /* t1 */, 0, 0)); /* add t1, sp, t1 */
        } else {
            riscv_emit_u32(c, rv64_I(6 /* t1 */, RV64_SP, 0, (int16_t)aligned, 0x13));
        }
        riscv_emit_u32(c, rv64_S(6 /* t1 */, RV64_RA, 2, 4, 0x23)); /* sw ra, 4(t1) */
        riscv_emit_u32(c, rv64_S(6 /* t1 */, RV64_S0, 2, 0, 0x23)); /* sw s0, 0(t1) */
        riscv_emit_u32(c, rv64_R(RV64_S0, 6 /* t1 */, 0, 0, 0));    /* add s0, t1, zero */
    } else {
        riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, (int16_t)(-(int32_t)total), 0x13));
        riscv_emit_u32(c, rv64_S(RV64_SP, RV64_RA, 2, (int16_t)(aligned + 4), 0x23)); /* sw ra, aligned+4(sp) */
        riscv_emit_u32(c, rv64_S(RV64_SP, RV64_S0, 2, (int16_t)aligned, 0x23));       /* sw s0, aligned(sp) */
        riscv_emit_u32(c, rv64_I(RV64_S0, RV64_SP, 0, (int16_t)aligned, 0x13));       /* addi s0, sp, aligned */
    }
    if (cur_fn && cur_fn->has_variadic_chain)
        BE(c)->core.emit_store(c, 7 /* t2 */, zero_cc_frame_base_reg(c),
                              zero_cc_frame_disp(c, -cur_fn->variadic_chain_off));
}

static void riscv32_emit_leave(ZeroCCCompiler *c) {
    ZeroCCFunction *cur_fn = (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count)
                             ? &c->syms.functions[c->lowering.current_func_idx] : NULL;
    bool is_isr = cur_fn && cur_fn->is_interrupt;

    if (!c->lowering.is_frameless) {
        riscv_emit_u32(c, rv64_I(RV64_SP, RV64_S0, 0, 0, 0x13));  /* addi sp, s0, 0 */
        riscv_emit_u32(c, rv64_I(RV64_RA, RV64_SP, 2, 4, 0x03));  /* lw ra, 4(sp) */
        riscv_emit_u32(c, rv64_I(RV64_S0, RV64_SP, 2, 0, 0x03));  /* lw s0, 0(sp) */
        riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, zc_target_caller_arg_offset(c), 0x13));
    }
    if (is_isr) {
        static const int caller_regs[15] = {5, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17, 28, 29, 30, 31};
        for (int r = 0; r < 15; r++) {
            riscv_emit_u32(c, rv64_I(caller_regs[r], RV64_SP, 2, (int16_t)(r * 4), 0x03));
        }
        riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, (int16_t)(16 * 4), 0x13));
    }
}

static void riscv32_emit_epilogue(ZeroCCCompiler *c) {
    riscv32_emit_leave(c);
    riscv64_emit_ret(c);
}

static void riscv32_emit_push_reg(ZeroCCCompiler *c, int reg) {
    riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, -4, 0x13));     /* addi sp, sp, -4 */
    riscv_emit_u32(c, rv64_S(RV64_SP, RV_REG(reg), 2, 0, 0x23));  /* sw reg, 0(sp) */
}

static void riscv32_emit_pop_reg(ZeroCCCompiler *c, int reg) {
    riscv_emit_u32(c, rv64_I(RV_REG(reg), RV64_SP, 2, 0, 0x03));  /* lw reg, 0(sp) */
    riscv_emit_u32(c, rv64_I(RV64_SP, RV64_SP, 0, 4, 0x13));      /* addi sp, sp, 4 */
}

/* =========================================================================
 * Sprint 173 (rv32 i64 Phase 3): 64-bit div/rem via libgcc.
 *
 * RV32 has no native 64-bit div/rem instruction, so the OP_DIV64/MOD64/
 * UDIV64/UMOD64 pair ops lower to a call to libgcc's __divdi3/__moddi3/
 * __udivdi3/__umoddi3. On rv32 a 64-bit value occupies two GPRs, so the
 * signature is effectively:
 *
 *     long long f(long long a, long long b);
 *     args:  a0 = a.lo, a1 = a.hi, a2 = b.lo, a3 = b.hi
 *     result: a0 = r.lo, a1 = r.hi
 *
 * The provider is the committed rv32 libgcc shim (third_party/vendor/
 * musl-cross/riscv32/lib/libgcc.a, built by tools/setup_musl_cross.sh):
 * the raw own-link path adds it to the link (main.c), and the -S text
 * path resolves it from the same archive through the musl wrapper.
 * zero_rt must NOT define these on rv32 (single-provider rule, Sprint 167).
 * ========================================================================= */

/* Call emitter shared with the RV64 table (auipc+jalr + R_RISCV_CALL_PLT
 * reloc for undefined symbols). */
extern void riscv64_emit_call(ZeroCCCompiler *c, const char *func_name);

#define RV32_A0 10
#define RV32_A1 11
#define RV32_A2 12
#define RV32_A3 13

static void riscv32_emit_64div_call(ZeroCCCompiler *c, const char *fn,
                                    int dlo, int dhi,
                                    int a_lo, int a_hi, int b_lo, int b_hi) {
    /* Copy (a_lo, a_hi, b_lo, b_hi) -> (a0..a3) alias-safely. Writing
     * T[i] clobbers a source a later step still reads (S[j] == T[i],
     * j > i); stash such a source in a reserved scratch first. The S
     * registers are distinct (disjoint live GPR64 pairs; spilled operands
     * reload into the (t1,t3)/(t4,t6) scratch pairs, also disjoint), so at
     * most one j conflicts per step and at most three stash events across
     * the four steps. Stash slots t0/t2/t5 are reserved and unallocatable
     * on rv32 (regalloc.h): no live allocatable value sits in one, and none
     * collides with a0-a3 or the GPR64 callee-saved pool. */
    int T[4] = {RV32_A0, RV32_A1, RV32_A2, RV32_A3};
    int S[4] = {a_lo, a_hi, b_lo, b_hi};
    int stash[4] = {-1, -1, -1, -1};
    static const int stash_pool[] = {RV64_T0, 7 /* t2 */, RV64_T5};
    int stash_n = 0;
    for (int i = 0; i < 4; i++) {
        if (S[i] == T[i]) continue;
        for (int j = i + 1; j < 4; j++) {
            if (S[j] == T[i] && stash[j] < 0) {
                stash[j] = stash_pool[stash_n++];
                riscv_emit_u32(c, rv64_I(RV_REG(stash[j]), RV_REG(S[j]), 0, 0, 0x13)); /* mv */
            }
        }
        int src = (stash[i] >= 0) ? stash[i] : S[i];
        riscv_emit_u32(c, rv64_I(RV_REG(T[i]), RV_REG(src), 0, 0, 0x13));            /* mv */
    }
    riscv64_emit_call(c, fn);  /* auipc+jalr + R_RISCV_CALL_PLT reloc */
    /* Result (a0, a1) -> (dlo, dhi). GPR64 pairs allocate only from the
     * callee-saved pool (s1, s2-s11) or the (t1,t3)/(t4,t6) spill-scratch
     * pairs, so dlo/dhi can never be a0/a1 - plain moves are alias-safe. */
    riscv_emit_u32(c, rv64_I(RV_REG(dlo), RV32_A0, 0, 0, 0x13));  /* mv dlo, a0 */
    riscv_emit_u32(c, rv64_I(RV_REG(dhi), RV32_A1, 0, 0, 0x13));  /* mv dhi, a1 */
}

void riscv32_emit_div64(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi) {
    riscv32_emit_64div_call(c, "__divdi3", dlo, dhi, a_lo, a_hi, b_lo, b_hi);
}
void riscv32_emit_mod64(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi) {
    riscv32_emit_64div_call(c, "__moddi3", dlo, dhi, a_lo, a_hi, b_lo, b_hi);
}
void riscv32_emit_udiv64(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi) {
    riscv32_emit_64div_call(c, "__udivdi3", dlo, dhi, a_lo, a_hi, b_lo, b_hi);
}
void riscv32_emit_umod64(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi) {
    riscv32_emit_64div_call(c, "__umoddi3", dlo, dhi, a_lo, a_hi, b_lo, b_hi);
}

/* RISC-V 32-bit backend instance.
 *
 * Zero-initialized here; riscv32_init_backend() populates it from the
 * RV64 table (see zero_cc_init_backends_once in backend_registry.c).
 * All lookups go through zero_cc_get_backend(), which always runs the
 * init first, so the table is never observed half-built. */
ZeroCCISABackend riscv32_backend;

/* RV32's own int128 group: the backend struct copy below shares the RV64
 * group pointers, but RV32 overrides int128 fields - writing them through
 * the shared pointer would clobber RV64's group. */
static ZeroCCBackendSIMD128 riscv32_simd128;
static ZeroCCBackendRVV riscv32_rvv;
static ZeroCCBackendInt128 riscv32_int128;

void riscv32_init_backend(void) {
    /* Inherit every shared MC emitter from the fully static-initialized
     * RV64 table (asm pointers are filled in afterwards by
     * riscv64_init_asm_emission, which is called for both tables). */
    riscv32_backend = riscv64_backend;
    riscv32_simd128 = *riscv64_backend.simd128;
    riscv32_backend.simd128 = &riscv32_simd128;
    riscv32_rvv = *riscv64_backend.rvv;
    riscv32_backend.rvv = &riscv32_rvv;
    riscv32_int128 = *riscv64_backend.int128;
    riscv32_backend.int128 = &riscv32_int128;
    riscv32_backend.isa = ISA_RISCV32;
    riscv32_backend.conv = &riscv32_conv;
    riscv32_backend.core.emit_prologue = riscv32_emit_prologue;
    riscv32_backend.core.emit_leave = riscv32_emit_leave;
    riscv32_backend.core.emit_epilogue = riscv32_emit_epilogue;
    riscv32_backend.core.emit_push_reg = riscv32_emit_push_reg;
    riscv32_backend.core.emit_pop_reg = riscv32_emit_pop_reg;
    /* RV32 has no GPR128 pair pool and no 128-bit multiply helpers
     * (32-bit words cannot host a (lo, hi) scratch pair the way RV64's
     * (t1,t3)/(t4,t5) do). */
    riscv32_backend.g128_scratch_lo[0] = 0;
    riscv32_backend.g128_scratch_lo[1] = 0;
    riscv32_backend.g128_scratch_hi[0] = 0;
    riscv32_backend.g128_scratch_hi[1] = 0;
    riscv32_backend.g128_scratch_pair_count = 0;
    riscv32_backend.int128->emit_mul128_spilled = NULL;
    riscv32_backend.int128->emit_mul128_mixed = NULL;

    /* Sprint 170 (rv32 i64): the 64-bit pair ops need reserved spill-scratch
     * pairs. Reuse the GPR128 pair slots (t1,t3) / (t4,t6) - on rv32 there
     * are no 128-bit values, so the pairs are exclusively GPR64 scratch. The
     * pair emitters additionally use t0 (5) and t5 (30) as carry/shift
     * scratch, and t2 (7) is unallocatable on rv32 (see regalloc.h) so it
     * serves as the MUL64 third scratch. None of these is clobbered by
     * emit_load/emit_store (large offsets use t5 only) or emit_mov_imm
     * (rv32 writes only the destination). */
    riscv32_backend.g128_scratch_lo[0] = 6;   /* t1 */
    riscv32_backend.g128_scratch_hi[0] = 28;  /* t3 */
    riscv32_backend.g128_scratch_lo[1] = 29;  /* t4 */
    riscv32_backend.g128_scratch_hi[1] = 31;  /* t6 */
    riscv32_backend.g128_scratch_pair_count = 2;

    /* The RV64 table inherited 128-bit emitters; keep them (dead on rv32 -
     * the lowering rejects 128-bit) but install the 64-bit pair emitters. */
    riscv32_backend.int128->emit_add64 = riscv64_emit_add64;
    riscv32_backend.int128->emit_sub64 = riscv64_emit_sub64;
    riscv32_backend.int128->emit_mul64 = riscv64_emit_mul64;
    riscv32_backend.int128->emit_and64 = riscv64_emit_and64;
    riscv32_backend.int128->emit_or64 = riscv64_emit_or64;
    riscv32_backend.int128->emit_xor64 = riscv64_emit_xor64;
    riscv32_backend.int128->emit_not64 = riscv64_emit_not64;
    riscv32_backend.int128->emit_neg64 = riscv64_emit_neg64;
    riscv32_backend.int128->emit_shl64 = riscv64_emit_shl64;
    riscv32_backend.int128->emit_shr64 = riscv64_emit_shr64;
    riscv32_backend.int128->emit_sar64 = riscv64_emit_sar64;
    riscv32_backend.int128->emit_cmp64 = riscv64_emit_cmp64;
    riscv32_backend.int128->emit_mov64 = riscv64_emit_mov64;
    riscv32_backend.int128->emit_load64 = riscv64_emit_load64;
    riscv32_backend.int128->emit_store64 = riscv64_emit_store64;
    riscv32_backend.int128->emit_zext32_64 = riscv64_emit_zext32_64;
    riscv32_backend.int128->emit_sext32_64 = riscv64_emit_sext32_64;
    riscv32_backend.int128->emit_trunc64_32 = riscv64_emit_trunc64_32;
    riscv32_backend.int128->emit_mov64_imm = riscv64_emit_mov64_imm;
    /* Sprint 173 (rv32 i64 Phase 3): 64-bit div/rem via libgcc __*di3. */
    riscv32_backend.int128->emit_div64 = riscv32_emit_div64;
    riscv32_backend.int128->emit_mod64 = riscv32_emit_mod64;
    riscv32_backend.int128->emit_udiv64 = riscv32_emit_udiv64;
    riscv32_backend.int128->emit_umod64 = riscv32_emit_umod64;
    /* Sprint 174 (rv32 i64 Phase 4): 64-bit overflow check. */
    riscv32_backend.int128->emit_ovf_trap64 = riscv32_emit_ovf_trap64;
}

size_t riscv_emit_pair_jcond(ZeroCCCompiler *c, int cond) {
    RiscvPairBranch steps[3];
    const int n = riscv_pair_branches(c, cond, steps);
    c->lowering.cmp_is_64 = 0;
    for (int i = 0; i < n; ++i) {
        const RiscvPairBranch b = steps[i];
        const int skip = 4 * (n - i + !b.taken);
        riscv_emit_u32(c, rv64_B(RV_REG(b.lhs), RV_REG(b.rhs), b.funct3, skip));
    }
    const size_t patch_pos = me_get_offset(c);
    riscv_emit_u32(c, rv64_J(0, 0));
    return patch_pos;
}
